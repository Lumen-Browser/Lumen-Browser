use adblock::lists::{FilterSet, ParseOptions};
use adblock::Engine;
use std::fs;
use std::path::Path;

fn build_dat(files: &[&str], out_path: &Path) {
    let mut filter_set = FilterSet::new(false);
    for path in files {
        let content = fs::read_to_string(path).expect("failed to read filter list");
        filter_set.add_filter_list(content, ParseOptions::default());
    }
    let engine = Engine::new_with_filter_set(filter_set);
    let bytes = engine.serialize();
    fs::write(out_path, &bytes).expect("failed to write .dat");
    println!("Wrote {} ({} bytes)", out_path.display(), bytes.len());
}

fn main() {
    let dir = Path::new("/Users/sidharth/development/Lumen-Browser/chromium/adblock_lists");
    build_dat(
        &[
            "/Users/sidharth/development/Lumen-Browser/chromium/adblock_lists/easylist.txt",
            "/Users/sidharth/development/Lumen-Browser/chromium/adblock_lists/easyprivacy.txt",
            "/Users/sidharth/development/Lumen-Browser/chromium/adblock_lists/peter_lowe.txt",
            "/Users/sidharth/development/Lumen-Browser/chromium/adblock_lists/ublock_filters.txt",
            "/Users/sidharth/development/Lumen-Browser/chromium/adblock_lists/ublock_unbreak.txt",
        ],
        &dir.join("moderate.dat"),
    );
    build_dat(
        &[
            "/Users/sidharth/development/Lumen-Browser/chromium/adblock_lists/easylist.txt",
            "/Users/sidharth/development/Lumen-Browser/chromium/adblock_lists/easyprivacy.txt",
            "/Users/sidharth/development/Lumen-Browser/chromium/adblock_lists/peter_lowe.txt",
            "/Users/sidharth/development/Lumen-Browser/chromium/adblock_lists/ublock_filters.txt",
            "/Users/sidharth/development/Lumen-Browser/chromium/adblock_lists/ublock_unbreak.txt",
            "/Users/sidharth/development/Lumen-Browser/chromium/adblock_lists/ublock_privacy.txt",
            "/Users/sidharth/development/Lumen-Browser/chromium/adblock_lists/ublock_annoyances.txt",
        ],
        &dir.join("strict.dat"),
    );
}
