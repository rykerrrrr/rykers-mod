// Compiles the hook layer (C++) and the shader. No downloads: the compilers are those of Visual Studio and the Windows SDK.
use std::path::PathBuf;
use std::process::Command;

fn main() {
    for f in ["hook/hook.cpp", "hook/box.cpp", "hook/slots.c", "shader/map.hlsl", "build.rs"] {
        println!("cargo:rerun-if-changed={f}");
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

fn fxc() -> PathBuf {
    let kits = PathBuf::from(r"C:\Program Files (x86)\Windows Kits\10\bin");
    let mut all: Vec<PathBuf> = std::fs::read_dir(&kits).expect("the Windows SDK").flatten().map(|d| d.path().join(r"x64\fxc.exe")).filter(|p| p.is_file()).collect();
    all.sort();
    all.pop().expect("fxc.exe of the Windows SDK")
}
