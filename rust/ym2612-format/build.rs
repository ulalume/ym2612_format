use std::path::{Path, PathBuf};
use std::{env, fs};

fn main() {
    // Not canonicalized: cl.exe rejects the `\\?\` paths that gives on Windows.
    let manifest = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let root = manifest.ancestors().nth(2).expect("repository root");
    let src = root.join("src");
    let include = root.join("include");
    let miniz = root.join("third_party/miniz");
    let cmakelists = root.join("CMakeLists.txt");

    let mut library = cc::Build::new();
    library
        .cpp(true)
        .std("c++20")
        .warnings(false)
        .files(cpp_sources(&src))
        .includes([&include, &src, &miniz])
        .define(
            "YM2612_FORMAT_VERSION",
            format!("\"{}\"", project_version(&cmakelists)).as_str(),
        );
    if env::var("CARGO_CFG_TARGET_ENV").as_deref() == Ok("msvc") {
        library.flag("/EHsc");
    }
    library.compile("ym2612_format");

    cc::Build::new()
        .warnings(false)
        .file(miniz.join("miniz.c"))
        .compile("miniz");

    for path in [&src, &include, &miniz, &cmakelists] {
        println!("cargo:rerun-if-changed={}", path.display());
    }
}

/// Library sources, non-recursive so that src/cli is left out.
fn cpp_sources(dir: &Path) -> Vec<PathBuf> {
    let mut files: Vec<PathBuf> = fs::read_dir(dir)
        .expect("src directory not readable")
        .filter_map(|entry| Some(entry.ok()?.path()))
        .filter(|path| path.extension().is_some_and(|extension| extension == "cpp"))
        .collect();
    files.sort();
    files
}

/// Version from `project(ym2612_format VERSION x.y.z ...)`.
fn project_version(cmakelists: &Path) -> String {
    let text = fs::read_to_string(cmakelists).expect("CMakeLists.txt not readable");
    let (_, version) = text
        .split_once("project(ym2612_format VERSION ")
        .expect("no version in CMakeLists.txt");
    version.split_whitespace().next().unwrap().to_string()
}
