// SPDX-License-Identifier: BUSL-1.1
// docs/OgbCrates-rationale.md

use core::fmt;

use og_brawler_sys as sys;

/// A refusal from the C ABI, named after its `ogb_status`, or an ABI version mismatch.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum Error {
    /// `OGB_INVALID_ARGUMENT`.
    InvalidArgument,
    /// `OGB_BAD_SIZE`.
    BadSize,
    /// `OGB_BAD_VERSION`.
    BadVersion,
    /// `OGB_WRONG_THREAD`.
    WrongThread,
    /// `OGB_BAD_STATE`.
    BadState,
    /// `OGB_ALREADY_STARTED`.
    AlreadyStarted,
    /// `OGB_NOT_READY`.
    NotReady,
    /// `OGB_WRONG_ROLE`.
    WrongRole,
    /// `OGB_OPEN_FAILED`.
    OpenFailed,
    /// `OGB_NOT_IMPLEMENTED`.
    NotImplemented,
    /// `OGB_LOCAL_PLAYER_LIMIT`.
    LocalPlayerLimit,
    /// `OGB_NOT_CONNECTED`.
    NotConnected,
    /// `OGB_NO_LOCAL_PLAYER`.
    NoLocalPlayer,
    /// `OGB_HASH_MISMATCH`.
    HashMismatch,
    /// `OGB_NOT_WANTED`.
    NotWanted,
    /// `OGB_BAD_ANCHOR`.
    BadAnchor,
    /// `OGB_WORLD_TOO_DEEP`.
    WorldTooDeep,
    /// `OGB_BEYOND_ANCHOR_RANGE`.
    BeyondAnchorRange,
    /// A status code this crate does not name.
    Unknown(sys::ogb_status),
    /// The linked library reports an ABI version other than `OGB_ABI_VERSION`.
    AbiMismatch {
        /// The version the linked library reports.
        linked: u32,
    },
}

/// The crate's result type.
pub type Result<T> = core::result::Result<T, Error>;

impl Error {
    /// Every variant that names a C status, in code order.
    pub const NAMED: [Error; 18] = [
        Error::InvalidArgument,
        Error::BadSize,
        Error::BadVersion,
        Error::WrongThread,
        Error::BadState,
        Error::AlreadyStarted,
        Error::NotReady,
        Error::WrongRole,
        Error::OpenFailed,
        Error::NotImplemented,
        Error::LocalPlayerLimit,
        Error::NotConnected,
        Error::NoLocalPlayer,
        Error::HashMismatch,
        Error::NotWanted,
        Error::BadAnchor,
        Error::WorldTooDeep,
        Error::BeyondAnchorRange,
    ];

    /// The C status this error stands for; `None` for `AbiMismatch`.
    pub const fn status(self) -> Option<sys::ogb_status> {
        let code = match self {
            Error::InvalidArgument => sys::OGB_INVALID_ARGUMENT,
            Error::BadSize => sys::OGB_BAD_SIZE,
            Error::BadVersion => sys::OGB_BAD_VERSION,
            Error::WrongThread => sys::OGB_WRONG_THREAD,
            Error::BadState => sys::OGB_BAD_STATE,
            Error::AlreadyStarted => sys::OGB_ALREADY_STARTED,
            Error::NotReady => sys::OGB_NOT_READY,
            Error::WrongRole => sys::OGB_WRONG_ROLE,
            Error::OpenFailed => sys::OGB_OPEN_FAILED,
            Error::NotImplemented => sys::OGB_NOT_IMPLEMENTED,
            Error::LocalPlayerLimit => sys::OGB_LOCAL_PLAYER_LIMIT,
            Error::NotConnected => sys::OGB_NOT_CONNECTED,
            Error::NoLocalPlayer => sys::OGB_NO_LOCAL_PLAYER,
            Error::HashMismatch => sys::OGB_HASH_MISMATCH,
            Error::NotWanted => sys::OGB_NOT_WANTED,
            Error::BadAnchor => sys::OGB_BAD_ANCHOR,
            Error::WorldTooDeep => sys::OGB_WORLD_TOO_DEEP,
            Error::BeyondAnchorRange => sys::OGB_BEYOND_ANCHOR_RANGE,
            Error::Unknown(code) => return Some(code),
            Error::AbiMismatch { .. } => return None,
        };
        Some(code as sys::ogb_status)
    }

    /// The C name of the status, such as `OGB_WRONG_ROLE`.
    pub const fn name(self) -> &'static str {
        match self {
            Error::InvalidArgument => "OGB_INVALID_ARGUMENT",
            Error::BadSize => "OGB_BAD_SIZE",
            Error::BadVersion => "OGB_BAD_VERSION",
            Error::WrongThread => "OGB_WRONG_THREAD",
            Error::BadState => "OGB_BAD_STATE",
            Error::AlreadyStarted => "OGB_ALREADY_STARTED",
            Error::NotReady => "OGB_NOT_READY",
            Error::WrongRole => "OGB_WRONG_ROLE",
            Error::OpenFailed => "OGB_OPEN_FAILED",
            Error::NotImplemented => "OGB_NOT_IMPLEMENTED",
            Error::LocalPlayerLimit => "OGB_LOCAL_PLAYER_LIMIT",
            Error::NotConnected => "OGB_NOT_CONNECTED",
            Error::NoLocalPlayer => "OGB_NO_LOCAL_PLAYER",
            Error::HashMismatch => "OGB_HASH_MISMATCH",
            Error::NotWanted => "OGB_NOT_WANTED",
            Error::BadAnchor => "OGB_BAD_ANCHOR",
            Error::WorldTooDeep => "OGB_WORLD_TOO_DEEP",
            Error::BeyondAnchorRange => "OGB_BEYOND_ANCHOR_RANGE",
            Error::Unknown(_) => "an unknown ogb_status",
            Error::AbiMismatch { .. } => "an ABI version mismatch",
        }
    }

    /// `None` for `OGB_OK`, else the error that names the status.
    pub fn from_status(status: sys::ogb_status) -> Option<Error> {
        if status == sys::OGB_OK as sys::ogb_status {
            return None;
        }
        Some(
            Error::NAMED
                .into_iter()
                .find(|named| named.status() == Some(status))
                .unwrap_or(Error::Unknown(status)),
        )
    }
}

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match *self {
            Error::AbiMismatch { linked } => write!(
                f,
                "the linked og_brawler_capi reports ABI version {linked}; this crate is built for {}",
                sys::OGB_ABI_VERSION
            ),
            Error::Unknown(code) => write!(f, "unknown ogb_status {code}"),
            named => write!(
                f,
                "{} ({})",
                named.name(),
                named.status().unwrap_or_default()
            ),
        }
    }
}

impl std::error::Error for Error {}

pub(crate) fn check(status: sys::ogb_status) -> Result<()> {
    match Error::from_status(status) {
        None => Ok(()),
        Some(error) => Err(error),
    }
}
