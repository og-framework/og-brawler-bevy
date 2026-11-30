// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCrates-rationale.md · docs/OgbCrates-guards.md

use core::ffi::{CStr, c_char, c_void};
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::mpsc::{Receiver, SyncSender, sync_channel};
use std::sync::{Mutex, Once, OnceLock, TryLockError};

use og_brawler_sys as sys;

/// How many C++ log lines wait for a drain before new ones are dropped.
pub const LOG_CHANNEL_CAPACITY: usize = 4096;

/// The `log` target of every line the C++ side writes.
pub const LOG_TARGET: &str = "og_brawler::cpp";

struct LogLine {
    level: u32,
    text: String,
}

struct Channel {
    sender: SyncSender<LogLine>,
    receiver: Mutex<Receiver<LogLine>>,
}

static CHANNEL: OnceLock<Channel> = OnceLock::new();
static INSTALL: Once = Once::new();
static DROPPED: AtomicU64 = AtomicU64::new(0);
static REPORTED: AtomicU64 = AtomicU64::new(0);

extern "C" fn forward_line(_ctx: *mut c_void, level: u32, line: *const c_char) {
    if line.is_null() {
        return;
    }
    let text = unsafe { CStr::from_ptr(line) }
        .to_string_lossy()
        .into_owned();
    let Some(channel) = CHANNEL.get() else {
        return;
    };
    // ⛔G-01  docs/OgbCrates-guards.md
    if channel.sender.try_send(LogLine { level, text }).is_err() {
        DROPPED.fetch_add(1, Ordering::Relaxed);
    }
}

pub(crate) fn install() {
    INSTALL.call_once(|| {
        let (sender, receiver) = sync_channel(LOG_CHANNEL_CAPACITY);
        let _ = CHANNEL.set(Channel {
            sender,
            receiver: Mutex::new(receiver),
        });
        unsafe { sys::ogb_set_log_sink(Some(forward_line), core::ptr::null_mut()) };
    });
}

fn level_of(level: u32) -> log::Level {
    match level {
        sys::OGB_LOG_ERROR => log::Level::Error,
        sys::OGB_LOG_WARNING => log::Level::Warn,
        _ => log::Level::Info,
    }
}

fn forward(receiver: &Receiver<LogLine>) -> usize {
    let mut forwarded = 0;
    while let Ok(line) = receiver.try_recv() {
        log::log!(target: LOG_TARGET, level_of(line.level), "{}", line.text);
        forwarded += 1;
    }
    let dropped = DROPPED.load(Ordering::Relaxed);
    let reported = REPORTED.swap(dropped, Ordering::Relaxed);
    if dropped > reported {
        log::warn!(
            target: LOG_TARGET,
            "og-brawler: {} C++ log line(s) dropped: the log channel ({LOG_CHANNEL_CAPACITY} lines) was full",
            dropped - reported
        );
    }
    forwarded
}

pub(crate) fn try_drain() -> usize {
    match CHANNEL.get().map(|channel| channel.receiver.try_lock()) {
        Some(Ok(receiver)) => forward(&receiver),
        Some(Err(TryLockError::Poisoned(poisoned))) => forward(&poisoned.into_inner()),
        Some(Err(TryLockError::WouldBlock)) | None => 0,
    }
}

/// Forwards every waiting C++ log line to the `log` crate on this thread; returns how many it forwarded.
pub fn drain_log() -> usize {
    match CHANNEL.get() {
        Some(channel) => forward(&channel.receiver.lock().unwrap_or_else(|e| e.into_inner())),
        None => 0,
    }
}

/// How many C++ log lines were dropped because the channel was full, since the process started.
pub fn log_lines_dropped() -> u64 {
    DROPPED.load(Ordering::Relaxed)
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::ffi::CString;
    use std::sync::MutexGuard;
    use std::sync::atomic::AtomicBool;
    use std::sync::mpsc;
    use std::time::Duration;

    const OVERFLOW: u64 = 5;
    const PANIC_TEXT: &str = "og-brawler test: the logger panics on this line";

    struct Captured {
        level: log::Level,
        target: String,
        text: String,
    }

    struct Capture;

    static LINES: Mutex<Vec<Captured>> = Mutex::new(Vec::new());
    static CAPTURE: Capture = Capture;
    static PANIC_ON_TEXT: AtomicBool = AtomicBool::new(false);

    impl log::Log for Capture {
        fn enabled(&self, _metadata: &log::Metadata<'_>) -> bool {
            true
        }

        fn log(&self, record: &log::Record<'_>) {
            let text = record.args().to_string();
            if PANIC_ON_TEXT.load(Ordering::Relaxed) && text == PANIC_TEXT {
                panic!("{PANIC_TEXT}");
            }
            LINES
                .lock()
                .unwrap_or_else(|e| e.into_inner())
                .push(Captured {
                    level: record.level(),
                    target: record.target().to_string(),
                    text,
                });
        }

        fn flush(&self) {}
    }

    fn setup() -> MutexGuard<'static, ()> {
        static SERIAL: Mutex<()> = Mutex::new(());
        static LOGGER: Once = Once::new();
        let serial = SERIAL.lock().unwrap_or_else(|e| e.into_inner());
        LOGGER.call_once(|| {
            log::set_logger(&CAPTURE).unwrap();
            log::set_max_level(log::LevelFilter::Info);
        });
        install();
        drain_log();
        LINES.lock().unwrap_or_else(|e| e.into_inner()).clear();
        serial
    }

    fn push(text: &str) {
        let line = CString::new(text).unwrap();
        forward_line(core::ptr::null_mut(), sys::OGB_LOG_INFO, line.as_ptr());
    }

    fn captured() -> Vec<(log::Level, String, String)> {
        LINES
            .lock()
            .unwrap_or_else(|e| e.into_inner())
            .iter()
            .map(|line| (line.level, line.target.clone(), line.text.clone()))
            .collect()
    }

    #[test]
    fn a_full_channel_drops_counts_and_reports_the_overflow_without_blocking() {
        let _serial = setup();
        let before = log_lines_dropped();
        let (done_tx, done_rx) = mpsc::channel();
        std::thread::spawn(move || {
            for i in 0..LOG_CHANNEL_CAPACITY as u64 + OVERFLOW {
                push(&format!("og-brawler test line {i}"));
            }
            let _ = done_tx.send(());
        });
        assert!(
            done_rx.recv_timeout(Duration::from_secs(10)).is_ok(),
            "forward_line blocked on a full channel"
        );
        assert_eq!(log_lines_dropped() - before, OVERFLOW);

        assert_eq!(drain_log(), LOG_CHANNEL_CAPACITY);
        let lines = captured();
        let (forwarded, reports): (Vec<_>, Vec<_>) = lines
            .iter()
            .partition(|(level, _, _)| *level == log::Level::Info);
        assert_eq!(forwarded.len(), LOG_CHANNEL_CAPACITY);
        for (i, (_, target, text)) in forwarded.iter().enumerate() {
            assert_eq!(target, LOG_TARGET);
            assert_eq!(text, &format!("og-brawler test line {i}"));
        }
        assert_eq!(reports.len(), 1, "{reports:?}");
        let (level, target, text) = reports[0];
        assert_eq!(*level, log::Level::Warn);
        assert_eq!(target, LOG_TARGET);
        assert!(
            text.starts_with(&format!("og-brawler: {OVERFLOW} C++ log line(s) dropped")),
            "{text}"
        );

        assert_eq!(drain_log(), 0);
        assert_eq!(captured().len(), lines.len());
    }

    #[test]
    fn a_frame_drain_recovers_after_a_logger_panic_poisons_the_receiver() {
        let _serial = setup();
        PANIC_ON_TEXT.store(true, Ordering::Relaxed);
        push(PANIC_TEXT);
        let panicked = std::panic::catch_unwind(try_drain).is_err();
        PANIC_ON_TEXT.store(false, Ordering::Relaxed);
        assert!(panicked);
        assert!(CHANNEL.get().unwrap().receiver.is_poisoned());

        push("og-brawler test: after the poison");
        assert_eq!(try_drain(), 1);
        let texts: Vec<String> = captured().into_iter().map(|(_, _, text)| text).collect();
        assert_eq!(texts, ["og-brawler test: after the poison"]);
    }
}
