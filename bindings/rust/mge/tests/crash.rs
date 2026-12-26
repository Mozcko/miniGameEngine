//! Crash reports (#539)

#[test]
fn a_panic_leaves_a_report() {
    let directory = std::env::temp_dir().join(format!("mge-rust-crash-{}", std::process::id()));
    assert!(mge::crash::write("not installed").is_none());
    mge::crash::install(&directory, "Rust test", 5).unwrap();
    mge::crash::set_note("level", "7");
    assert!(std::panic::catch_unwind(|| panic!("no more disk")).is_err());
    let path = mge::crash::newest(&directory).expect("a report");
    let text = std::fs::read_to_string(&path).unwrap();
    mge::crash::remove();
    std::fs::remove_file(&path).unwrap();
    std::fs::remove_dir(&directory).unwrap();
    assert!(text.contains("Crash report of Rust test"));
    assert!(text.contains("no more disk"));
    assert!(text.contains("level: 7"));
    assert!(mge::crash::newest(&directory).is_none());
}
