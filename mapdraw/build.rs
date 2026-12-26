// Compiles the hook layer (C++) and the shader. No downloads: the compilers are those of Visual Studio and the Windows SDK.
use std::path::{Path, PathBuf};
use std::process::Command;

fn main() {
    for f in ["hook/hook.cpp", "hook/box.cpp", "hook/slots.c", "shader/map.hlsl", "build.rs"] {
        println!("cargo:rerun-if-changed={f}");
    }
    for v in ["WindowsSdkDir", "WindowsSDKDir", "WindowsSdkBinPath", "ProgramFiles(x86)"] {
        println!("cargo:rerun-if-env-changed={v}");
    }
    cc::Build::new().file("hook/slots.c").static_crt(true).compile("slots");
    cc::Build::new().cpp(true).file("hook/hook.cpp").file("hook/box.cpp").static_crt(true).std("c++20").flag("/EHsc").flag("/utf-8").warnings(false).compile("hook");
    println!("cargo:rustc-link-lib=dxguid");
    let out = PathBuf::from(std::env::var_os("OUT_DIR").unwrap());
    let fxc = fxc();
    for (name, profile, entry, defines) in [
        ("vs", "vs_5_1", "vs", &[][..]),
        ("skin", "vs_5_1", "vs", &["SKIN=1"][..]),
        ("solid", "ps_5_1", "ps", &["CUT=0", "LAID=0"][..]),
        ("cut", "ps_5_1", "ps", &["CUT=1", "LAID=0"][..]),
        ("decal", "ps_5_1", "ps", &["CUT=1", "LAID=1"][..]),
        ("stain", "ps_5_1", "ps", &["CUT=1", "LAID=2"][..]),
    ] {
        let mut c = Command::new(&fxc);
        c.args(["/nologo", "/O3", "/enable_unbounded_descriptor_tables", "/T", profile, "/E", entry]);
        for d in defines {
            c.args(["/D", d]);
        }
        let done = c.arg("/Fo").arg(out.join(format!("{name}.cso"))).arg("shader/map.hlsl").output().expect("fxc.exe");
        assert!(done.status.success(), "{name}: {}{}", String::from_utf8_lossy(&done.stdout), String::from_utf8_lossy(&done.stderr));
    }
}

/// fxc.exe of every version below a Windows SDK `bin` folder (or a version folder of its own).
fn probe(dir: &Path, out: &mut Vec<PathBuf>) {
    let direct = dir.join("x64").join("fxc.exe");
    if direct.is_file() {
        out.push(direct);
    }
    if let Ok(entries) = std::fs::read_dir(dir) {
        for d in entries.flatten() {
            let p = d.path().join("x64").join("fxc.exe");
            if p.is_file() {
                out.push(p);
            }
        }
    }
}

/// `KitsRoot10` from the registry, where Visual Studio puts the SDK root even when that is not the default folder.
fn registry_sdk() -> Option<PathBuf> {
    for (key, view) in [
        (r"HKLM\SOFTWARE\Microsoft\Windows Kits\Installed Roots", "/reg:64"),
        (r"HKLM\SOFTWARE\WOW6432Node\Microsoft\Windows Kits\Installed Roots", "/reg:64"),
        (r"HKLM\SOFTWARE\Microsoft\Windows Kits\Installed Roots", "/reg:32"),
    ] {
        let Ok(o) = Command::new("reg").args(["query", key, "/v", "KitsRoot10", view]).output() else { continue };
        if !o.status.success() {
            continue;
        }
        let text = String::from_utf8_lossy(&o.stdout);
        for line in text.lines() {
            if let Some((_, value)) = line.split_once("REG_SZ") {
                let value = value.trim();
                if !value.is_empty() {
                    return Some(PathBuf::from(value));
                }
            }
        }
    }
    None
}

fn fxc() -> PathBuf {
    let mut all: Vec<PathBuf> = Vec::new();
    for var in ["WindowsSdkDir", "WindowsSDKDir"] {
        if let Some(root) = std::env::var_os(var) {
            let root = PathBuf::from(root);
            probe(&root.join("bin"), &mut all);
            probe(&root, &mut all);
        }
    }
    if let Some(bin) = std::env::var_os("WindowsSdkBinPath") {
        probe(Path::new(&bin), &mut all);
        if let Some(parent) = Path::new(&bin).parent() {
            probe(parent, &mut all);
        }
    }
    if let Some(root) = registry_sdk() {
        probe(&root.join("bin"), &mut all);
        probe(&root, &mut all);
    }
    let mut defaults = vec![PathBuf::from(r"C:\Program Files (x86)\Windows Kits\10\bin")];
    if let Some(pf) = std::env::var_os("ProgramFiles(x86)") {
        defaults.push(Path::new(&pf).join("Windows Kits").join("10").join("bin"));
    }
    for d in &defaults {
        probe(d, &mut all);
    }
    all.sort();
    all.dedup();
    all.pop().unwrap_or_else(|| {
        panic!("fxc.exe was not found: install the Windows 10/11 SDK (Windows SDK compilers) or set WindowsSdkDir to its folder")
    })
}
