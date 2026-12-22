use std::fs;
use std::path::Path;
use ym2612_format::{convert, formats, parse, version, Error};

fn sample(name: &str) -> Vec<u8> {
    let path = Path::new(env!("CARGO_MANIFEST_DIR"))
        .join("../../test")
        .join(name);
    fs::read(&path).unwrap_or_else(|e| panic!("{}: {e}", path.display()))
}

#[test]
fn version_is_that_of_the_crate() {
    assert_eq!(version(), env!("CARGO_PKG_VERSION"));
}

#[test]
fn describes_the_formats() {
    let formats = formats();
    let find = |name: &str| formats.iter().find(|f| f.format == name).unwrap();
    let vgm = find("vgm");
    assert_eq!(vgm.extension, "vgm");
    assert_eq!(vgm.extensions, ["vgm", "vgz"]);
    assert!(vgm.can_read && !vgm.can_write && !vgm.is_text && !vgm.name.is_empty());
    assert!(find("mml").can_write && find("mml").is_text);
}

#[test]
fn parses_and_converts() {
    for name in ["acoustic bass.dmp", "bright piano.dmp", "organ.dmp"] {
        let data = sample(name);
        for format in [None, Some("dmp")] {
            let parsed = parse(&data, name, format).unwrap();
            assert_eq!(parsed.patches.len(), 1);
            assert!(parsed.warnings.is_empty());
            let patch = &parsed.patches[0];
            assert_eq!(patch.name, name);
            assert!(!patch.has_macros);
            let mml = patch.mml.as_ref().unwrap();
            assert_eq!(
                convert(&data, name, format, 0, "mml").unwrap(),
                mml.as_bytes()
            );
            assert_eq!(
                convert(mml.as_bytes(), "x.mml", None, 0, "dmp").unwrap(),
                data
            );
        }
    }
}

#[test]
fn reads_several_patches() {
    let data = sample("sample.opm");
    let parsed = parse(&data, "sample.opm", None).unwrap();
    let names: Vec<&str> = parsed.patches.iter().map(|p| p.name.as_str()).collect();
    assert_eq!(names, ["Test Instrument", "Warnings Test"]);
    assert_eq!(parsed.patches[1].algorithm, 3);
    assert_eq!(parsed.patches[1].feedback, 7);
    assert!(!parsed.warnings.is_empty());
    assert_eq!(
        convert(&data, "sample.opm", None, 1, "tfi").unwrap()[..2],
        [3, 7]
    );
}

#[test]
fn replaces_what_is_not_utf8() {
    let mut data = b"@1 fm 0 0 ; x\x83\n".to_vec();
    data.extend(b"0 0 0 0 0 0 0 0 0 0\n".repeat(4));
    assert_eq!(
        parse(&data, "x.mml", None).unwrap().patches[0].name,
        "x\u{fffd}"
    );
}

#[test]
fn reports_errors() {
    let data = sample("organ.dmp");
    let message = |result: Result<Vec<u8>, Error>| result.unwrap_err().to_string();
    assert!(message(convert(&data, "x", Some("nope"), 0, "tfi")).contains("nope"));
    assert!(message(convert(&data, "x.dmp", None, 7, "tfi")).contains("out of range"));
    assert!(message(convert(&data, "x.dmp", None, 0, "vgm")).contains("writing"));
    assert!(message(convert(&data, "x\0", None, 0, "tfi")).contains("NUL"));
    assert_eq!(
        parse(&[], "x.dmp", None).unwrap_err().to_string(),
        "Empty data"
    );
}
