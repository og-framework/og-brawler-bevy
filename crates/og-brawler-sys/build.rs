// SPDX-License-Identifier: BUSL-1.1
// docs/OgbBuild-rationale.md · docs/OgbBuild-guards.md

use std::env;
use std::fs;
use std::path::{Path, PathBuf};

const STATIC_LIBS: &[&str] = &[
    "og_brawler_capi",
    "og_brawler",
    "og_net",
    "og_simulation_jolt",
    "og_jolt_physics",
    "og_tickdriver",
    "og_simulation",
];

const SYSTEM_LIBS: &[&str] = &["ws2_32", "bcrypt"];

const CMAKE_CXX_FLAGS: &str = "/DWIN32 /D_WINDOWS /EHsc";
const CMAKE_CXX_FLAGS_RELEASE: &str = "/O2 /Ob2 /DNDEBUG";

const VS_CMAKE_SUFFIX: &str = r"Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe";

struct MapEntry {
    name: String,
    role: String,
    extern_path: String,
    unreal_path: String,
}

fn read_source_map(path: &Path) -> Vec<MapEntry> {
    let text = fs::read_to_string(path)
        .unwrap_or_else(|e| panic!("og-brawler-sys: cannot read {}: {e}", path.display()));
    let mut entries = Vec::new();
    for line in text.lines() {
        let line = line.trim();
        if line.is_empty() || line.starts_with('#') {
            continue;
        }
        let fields: Vec<&str> = line.split_whitespace().collect();
        assert!(
            fields.len() == 5,
            "og-brawler-sys: {}: '{line}' has {} fields, not 5",
            path.display(),
            fields.len()
        );
        entries.push(MapEntry {
            name: fields[0].to_string(),
            role: fields[1].to_string(),
            extern_path: fields[2].to_string(),
            unreal_path: fields[3].to_string(),
        });
    }
    assert!(
        entries.len() == 7,
        "og-brawler-sys: {} names {} repositories, not 7",
        path.display(),
        entries.len()
    );
    entries
}

fn vswhere_cmake() -> Option<PathBuf> {
    let program_files = env::var_os("ProgramFiles(x86)")?;
    let vswhere =
        PathBuf::from(program_files).join(r"Microsoft Visual Studio\Installer\vswhere.exe");
    let output = std::process::Command::new(vswhere)
        .args(["-latest", "-products", "*", "-property", "installationPath"])
        .output()
        .ok()?;
    let install = String::from_utf8(output.stdout).ok()?;
    let cmake = PathBuf::from(install.lines().next()?.trim()).join(VS_CMAKE_SUFFIX);
    cmake.is_file().then_some(cmake)
}

fn resolve_cmake() {
    let configured = env::var_os("CMAKE").map(PathBuf::from);
    if configured.as_ref().is_some_and(|p| p.is_file()) {
        return;
    }
    match vswhere_cmake() {
        Some(found) => {
            println!(
                "cargo:warning=og-brawler-sys: CMAKE={} does not exist; using Visual Studio's {}",
                configured.unwrap_or_default().display(),
                found.display()
            );
            unsafe { env::set_var("CMAKE", found) };
        }
        None => {
            println!(
                "cargo:warning=og-brawler-sys: CMAKE={} does not exist and vswhere found no Visual Studio CMake; using cmake from PATH",
                configured.unwrap_or_default().display()
            );
            unsafe { env::remove_var("CMAKE") };
        }
    }
}

fn library_file(name: &str) -> String {
    format!("{name}.lib")
}

fn main() {
    assert!(
        env::var("CARGO_CFG_TARGET_ENV").as_deref() == Ok("msvc"),
        "og-brawler-sys builds for the MSVC targets only"
    );

    let manifest = PathBuf::from(env::var_os("CARGO_MANIFEST_DIR").expect("CARGO_MANIFEST_DIR"));
    let repo = manifest
        .parent()
        .and_then(Path::parent)
        .expect("og-brawler-sys lives at crates/og-brawler-sys")
        .to_path_buf();
    let cpp = repo.join("cpp");
    let map_file = cpp.join("source_map.txt");

    // ⛔G-02  docs/OgbBuild-guards.md
    println!("cargo:rerun-if-env-changed=OGB_SOURCE_ROOT");
    println!("cargo:rerun-if-env-changed=CMAKE");
    for watched in [&cpp, &repo.join("include")] {
        println!("cargo:rerun-if-changed={}", watched.display());
    }

    let switch_root = env::var("OGB_SOURCE_ROOT").unwrap_or_default();
    for entry in read_source_map(&map_file)
        .iter()
        .filter(|e| e.role == "lib")
    {
        let dir = if switch_root.is_empty() {
            repo.join(&entry.extern_path)
        } else {
            Path::new(&switch_root).join(&entry.unreal_path)
        };
        assert!(
            dir.is_dir(),
            "og-brawler-sys: {} is missing at {}",
            entry.name,
            dir.display()
        );
        // ⛔G-01  docs/OgbBuild-guards.md
        println!("cargo:rerun-if-changed={}", dir.display());
    }

    let out = PathBuf::from(env::var_os("OUT_DIR").expect("OUT_DIR"));
    let build_tree = out.join("build");
    let stamp = out.join("ogb_source_root.txt");
    let previous = fs::read_to_string(&stamp).ok();
    if build_tree.exists() && previous.as_deref() != Some(switch_root.as_str()) {
        println!(
            "cargo:warning=og-brawler-sys: OGB_SOURCE_ROOT changed from '{}' to '{switch_root}'; deleting the CMake build tree {}",
            previous.unwrap_or_default(),
            build_tree.display()
        );
        fs::remove_dir_all(&build_tree).unwrap_or_else(|e| {
            panic!(
                "og-brawler-sys: cannot delete {}: {e}",
                build_tree.display()
            )
        });
    }
    fs::create_dir_all(&out).expect("OUT_DIR");
    fs::write(&stamp, &switch_root).expect("og-brawler-sys: cannot write the source-root stamp");

    resolve_cmake();
    let dst = cmake::Config::new(&cpp)
        .profile("Release")
        .no_default_flags(true)
        .define("CMAKE_CXX_FLAGS", CMAKE_CXX_FLAGS)
        .define("CMAKE_CXX_FLAGS_RELEASE", CMAKE_CXX_FLAGS_RELEASE)
        .define("CMAKE_MSVC_RUNTIME_LIBRARY", "MultiThreadedDLL")
        .define("OGB_BUILD_TESTS", "OFF")
        .build_target("og_brawler_capi")
        .build();

    let lib_dir = dst.join("build").join("lib").join("Release");
    let mut built: Vec<String> = fs::read_dir(&lib_dir)
        .unwrap_or_else(|e| panic!("og-brawler-sys: cannot list {}: {e}", lib_dir.display()))
        .filter_map(|e| e.ok())
        .map(|e| e.file_name().to_string_lossy().into_owned())
        .filter(|n| n.ends_with(".lib"))
        .collect();
    built.sort();
    let mut expected: Vec<String> = STATIC_LIBS.iter().map(|n| library_file(n)).collect();
    expected.sort();
    assert!(
        built == expected,
        "og-brawler-sys: {} holds {built:?}, but build.rs links {expected:?}; update STATIC_LIBS",
        lib_dir.display()
    );

    println!("cargo:rustc-link-search=native={}", lib_dir.display());
    for lib in STATIC_LIBS {
        println!("cargo:rustc-link-lib=static={lib}");
    }
    for lib in SYSTEM_LIBS {
        println!("cargo:rustc-link-lib=dylib={lib}");
    }
}
