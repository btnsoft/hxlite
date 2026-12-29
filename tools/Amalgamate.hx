package tools;

class Amalgamate {
    static function sources():Array<String> {
        var list = ~/add_library\(libhxl STATIC(.*?)\)/s;
        require(list.match(read("CMakeLists.txt")),"Missing libhxl source list");
        var names = CSource.matches(list.matched(1),~/src\/(\w+\.c)/g);
        for (f in FS.readDirectory("src")) if (f.endsWith(".c") && f!="embed.c")
            require(names.contains(f),"Not part of the library: " + f);
        return names;
    }

    static function embedded():String {
        var dir = temp(), exe = dir+"/embed", inc = dir+"/std.inc";
        checked(["cc","-std=c17","-pedantic-errors","-o",exe,"src/embed.c"]);
        checked([exe,inc,"src/std"].concat(files("src/std",".hx")));
        return read(inc);
    }

    /** LICENSE as lines of a C comment: the single file is often copied without the rest. */
    static function licenseLines():String {
        var text = read("LICENSE").rtrim();
        require(text.indexOf("*/")<0,"LICENSE would end the comment");
        return [for (line in text.split("\n")) (" * "+line).rtrim()+"\n"].join("");
    }

    static function build():String {
        var names = sources();
        var units = new Map<String,CSource>();
        var order:Array<String> = [];
        var system = new Map<String,Bool>();
        function load(name:String,header:Bool) {
            if (units.exists(name) || name=="libhxl.h" || name=="std_files.inc") return;
            var text = read("src/"+name);
            units[name] = new CSource(text,!header);
            for (p in CSource.matches(text,~/^#include (<[^>]+>)/gm)) system[p] = true;
            for (p in CSource.matches(text,~/^#include "([^"]+)"/gm)) load(p,true);
            if (header) order.push(name);
        }
        for (n in names) load(n,false);
        var exports = new Map<String,Bool>();
        // Read the declarations as C. The C++ linkage braces would group them into one block.
        var header = read("include/libhxl.h");
        var linkage = ~/^#ifdef __cplusplus\s+(extern "C" \{|\})\s+#endif/gm;
        new CSource(linkage.replace(header,"")).declarations((n,k) -> {if (k=="proto") exports[n] = true;});
        require(exports.exists("hxl_new") && exports.exists("hxl_output"), "Missing public API declarations");
        var shared = new Map<String,String>();
        for (n in order) units[n].declarations((id,kind) -> {shared[id] = kind;});
        var owners = new Map<String,Array<String>>();
        for (n in names) units[n].owned(shared,exports,function(id) {
            require(!exports.exists(id),id+" is public and also internal to " + n);
            if (!owners.exists(id)) owners[id] = [];
            if (!owners[id].contains(n)) owners[id].push(n);
        });
        var common = [for (id => kind in shared) if (kind=="var") id=>"hxl_i_"+id];
        var out = new StringBuf();
        out.add('/* hxlite in one file, made by tools/Amalgamate.hx from src/ and include/. Do not edit.\n'
            + ' * Compile as C17 next to libhxl.h. On POSIX link with -pthread -lm.\n *\n'
            + licenseLines() + ' */\n#define HXL_SINGLE_FILE\n'
            + '/* os.c calls the system; -DHXL_NO_OS leaves that out and nothing but ISO C17 stays. */\n'
            + '#if !defined(HXL_NO_OS) && !defined(_WIN32) && !defined(__APPLE__) && !defined(_XOPEN_SOURCE)\n'
            + '#define _XOPEN_SOURCE 700\n#endif\n#include "libhxl.h"\n\n');
        for (h in sorted([for (k in system.keys()) k])) out.add("#include "+h+"\n");
        for (n in order.concat(names)) {
            var header = !n.endsWith(".c");
            var mine = common.copy();
            if (!header) for (id => files in owners) {
                if (files.contains(n) && (files.length>1 || shared.exists(id)) && !units[n].macros.contains(id) && !common.exists(id))
                    mine[id] = id + "_" + Path.withoutExtension(n);
            }
            out.add("\n/* ======== "+n+" ======== */\n");
            units[n].write(out,mine,exports,header,embedded);
        }
        return ~/\n{3,}/g.replace(out.toString().replace("#define FN(name) bool name(", "#define FN(name) static bool name("),"\n\n");
    }

    public static function generate(dst:String, check:Bool) {
        var body = build();
        var stale = [];
        for (name in ["libhxl.c","libhxl.h"]) {
            var data = name=="libhxl.c" ? body : read("include/libhxl.h");
            var path = dst+"/"+name;
            if (!check) save(path,data);
            if (!file(path) || File.getBytes(path).compare(haxe.io.Bytes.ofString(data))!=0) stale.push(name);
            else Sys.println(digest(path) + " " + FS.stat(path).size + " " + name);
        }
        require(stale.length==0, "Out of date: " + stale.join(", "));
    }

    public static function mainCommand(args:Array<String>) {
        var opt = new Options(args,["check"],["out"]);
        generate(opt.get("out","dist"),opt.has("check"));
    }
}
