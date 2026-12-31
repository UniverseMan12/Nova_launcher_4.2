use sha2::{Digest, Sha256};

fn main() {
    println!("cargo:rerun-if-changed=../build/bundle.zip");
    // The digest names the unpacked runtime folder, so versions never mix.
    if std::env::var_os("CARGO_FEATURE_BUNDLED").is_some() {
        let bundle = std::fs::read("../build/bundle.zip").expect("run scripts/stage-release.mjs before building a bundled launcher");
        println!("cargo:rustc-env=NOVA_BUNDLE_SHA256={:x}", Sha256::digest(&bundle));
    }
    tauri_build::build()
}
