package tools;

class CheckC17 {
    public static final flags = ["-std=c17","-Wall","-Wextra","-Wpedantic","-pedantic-errors","-Werror"];
    static final cc = "/usr/bin/cc";

    // Parse CMake's quoted command line without evaluating it.
    static function words(s:String):Array<String> {
        var out = [], token = new StringBuf(), quote = "", i = 0;
        while (i < s.length) {
            var ch = s.charAt(i++);
            if (ch == "\\" && quote != "'") {
                require(i < s.length,"Incomplete command escape");
                token.add(s.charAt(i++));
            } else if (quote != "") {
                if (ch == quote) quote = ""; else token.add(ch);
            } else if (ch == "'" || ch == '"') quote = ch;
            else if (ch.isSpace(0)) {
                if (token.length>0) out.push(token.toString());
                token = new StringBuf();
            } else token.add(ch);
        }
        require(quote == "", "Unclosed quote in compile command");
        if (token.length>0) out.push(token.toString());
        return out;
    }

    public static function preflight() {
        checked([cc].concat(flags).concat(["-Iinclude","-fsyntax-only","tests/api/host.c"]));
        Sys.println("PASS C17 header and host syntax (no library linked)");
    }

    public static function audit(source:String, out:String) {
        var src = Path.removeTrailingSlashes(FS.fullPath(source));
        require(!~/^CMAKE_CXX_COMPILER:/m.match(read(out+"/CMakeCache.txt")),"Use project(hxlite LANGUAGES C)");
        var bad = ["C","cc","cpp","cxx","c++","hpp","hxx","hh","m","mm"];
        for (p in files(src)) require(!bad.contains(Path.extension(p)),"Unexpected native source " + p);
        var rows:Array<Dynamic> = json(out+"/compile_commands.json");
        require(rows.length>0,"No compile commands");
        var host = false, library = false;
        for (row in rows) {
            var path = FS.fullPath(Path.isAbsolute(row.file) ? row.file : Path.join([row.directory,row.file]));
            var args:Array<String> = row.arguments ?? words(row.command);
            require(path.endsWith(".c") && path.startsWith(src+"/"),"Unexpected input " + path);
            require(args.length>0 && ["cc","clang","gcc"].contains(Path.withoutDirectory(args[0])),"Unexpected driver " + args[0]);
            require(args.filter(s -> s.startsWith("-std=")).join(" ")=="-std=c17",path+" needs exactly one -std=c17");
            require(args.contains("-pedantic-errors"),"Missing -pedantic-errors on "+path);
            for (i in 0...args.length) {
                var arg = args[i];
                if (!arg.startsWith("-")) continue;
                require(!arg.contains("++") && (!arg.startsWith("-x") || arg=="-xc" || (arg=="-x" && args[i+1]=="c")),
                    "Foreign language flag " + arg);
            }
            if (path==src+"/tests/api/host.c") host = true;
            if (path.startsWith(src+"/src/")) library = true;
        }
        require(host && library,"Missing C library or host contract");
        Sys.println("PASS strict C17 build commands: " + rows.length);
    }

    public static function link(source:String, out:String, ?env:Map<String,String>) {
        var lib = out+"/libhxl.a", host = out+"/independent_host";
        require(file(lib),"Missing libhxl.a");
        checked([cc].concat(flags).concat(["-I",source+"/include",root+"/tests/api/host.c",lib,"-lm","-o",host]),null,env);
        for (p in [out+"/hxl",out+"/hxl_embed_smoke",host]) {
            var listing = checked(["otool","-L",p],null,env);
            Sys.print(listing);
            for (line in lines(listing).slice(1)) {
                var dep = line.trim().split(" (")[0];
                require(["/usr/lib/libSystem.B.dylib","/usr/lib/libm.dylib"].contains(dep),"Unexpected runtime dependency "+dep);
            }
        }
        var r = run([host],out,env,15);
        require(r.code==0 && r.out=="PASS C17 host contract\n" && r.err=="","Host failed: " + r.out + r.err);
        Sys.print(r.out);
    }

    public static function mainCommand(args:Array<String>) {
        if (args.length==0) return preflight();
        require(args.length==3 && ["--audit","--link"].contains(args[0]),"check_c17 [--audit|--link SOURCE BUILD]");
        var source = FS.fullPath(args[1]), out = FS.fullPath(args[2]);
        if (args[0]=="--audit") audit(source,out); else link(source,out);
    }
}
