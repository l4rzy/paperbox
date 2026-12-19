// SPDX-FileCopyrightText: 2026 l4rzy <me@23ro.org>
// SPDX-License-Identifier: GPL-3.0-or-later

use std::env;
use std::path::{Path, PathBuf};

fn has_static(library_dir: &Path) -> bool {
    library_dir.join("libpaperbox.a").is_file()
}

fn has_shared(library_dir: &Path, target_os: &str) -> bool {
    match target_os {
        "macos" | "ios" => library_dir.join("libpaperbox.dylib").is_file(),
        "windows" => {
            library_dir.join("paperbox.dll").is_file() || library_dir.join("paperbox.lib").is_file()
        }
        _ => library_dir.join("libpaperbox.so").is_file(),
    }
}

fn env_flag(name: &str) -> bool {
    env::var(name).is_ok_and(|value| !value.is_empty() && value != "0")
}

fn find_library_dir(manifest_dir: &Path, target_os: &str) -> PathBuf {
    if let Some(directory) = env::var_os("PAPERBOX_LIB_DIR") {
        return PathBuf::from(directory);
    }
    for relative in ["../../build/src/host", "../../build/host/src/host"] {
        let candidate = manifest_dir.join(relative);
        if has_static(&candidate) || has_shared(&candidate, target_os) {
            return candidate;
        }
    }
    panic!(
        "Paperbox host library not found. Build the CMake project or set PAPERBOX_LIB_DIR to the \
         directory containing libpaperbox.a or libpaperbox.so."
    );
}

fn main() {
    println!("cargo:rerun-if-env-changed=PAPERBOX_LIB_DIR");
    println!("cargo:rerun-if-env-changed=PAPERBOX_LINK_KIND");
    println!("cargo:rerun-if-env-changed=PAPERBOX_ASAN");

    let manifest_dir =
        PathBuf::from(env::var_os("CARGO_MANIFEST_DIR").expect("CARGO_MANIFEST_DIR is set"));
    let target_os = env::var("CARGO_CFG_TARGET_OS").unwrap_or_default();
    let library_dir = find_library_dir(&manifest_dir, &target_os);
    assert!(
        library_dir.is_dir(),
        "PAPERBOX_LIB_DIR does not exist: {}",
        library_dir.display()
    );

    let static_library = has_static(&library_dir);
    let shared_library = has_shared(&library_dir, &target_os);
    let asan = env_flag("PAPERBOX_ASAN");
    let link_kind = env::var("PAPERBOX_LINK_KIND")
        .unwrap_or_default()
        .to_ascii_lowercase();
    let use_shared = match link_kind.as_str() {
        "shared" | "dynamic" => {
            assert!(
                shared_library,
                "PAPERBOX_LINK_KIND requests a shared library, but none exists in {}",
                library_dir.display()
            );
            true
        }
        "static" => {
            assert!(
                static_library,
                "PAPERBOX_LINK_KIND requests a static library, but libpaperbox.a is missing in {}",
                library_dir.display()
            );
            false
        }
        _ => {
            assert!(
                shared_library || static_library,
                "No Paperbox host library found in {}",
                library_dir.display()
            );
            shared_library
        }
    };

    if static_library {
        println!(
            "cargo:rerun-if-changed={}",
            library_dir.join("libpaperbox.a").display()
        );
    }
    println!("cargo:rustc-link-search=native={}", library_dir.display());
    if asan {
        if matches!(target_os.as_str(), "macos" | "ios") {
            println!("cargo:rustc-link-arg=-fsanitize=address");
        } else if target_os != "windows" {
            println!("cargo:rustc-link-lib=dylib=asan");
        }
    }
    if use_shared {
        println!("cargo:rustc-link-lib=dylib=paperbox");
        if matches!(
            target_os.as_str(),
            "linux" | "android" | "freebsd" | "netbsd" | "openbsd"
        ) {
            println!("cargo:rustc-link-arg=-Wl,-rpath,{}", library_dir.display());
        }
        return;
    }

    println!("cargo:rustc-link-lib=static=paperbox");
    match target_os.as_str() {
        "macos" | "ios" => {
            println!("cargo:rustc-link-lib=dylib=c++");
        }
        "windows" => {}
        _ => {
            println!("cargo:rustc-link-lib=dylib=stdc++");
            println!("cargo:rustc-link-lib=dylib=dl");
        }
    }
    for library in ["z", "md", "pthread", "m"] {
        println!("cargo:rustc-link-lib=dylib={library}");
    }
}
