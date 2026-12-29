package tools;

import tests.compare.Conformance;
import tests.compare.Corpus;
import tests.compare.Extra;
import tests.compare.Upstream;

class Verify {
    static function nativeTests(xml:String) {
        var passed = new Map<String,Bool>();
        function visit(node:Xml) {
            for (test in node.elements()) {
                if (test.nodeName != "testcase") {
                    visit(test);
                    continue;
                }
                var name = test.get("name");
                require(!passed.exists(name) && test.get("status")=="run","Repeated or skipped test " + name);
                for (child in test.elements())
                    require(!["skipped","failure","error"].contains(child.nodeName),"Failed or skipped test " + name);
                passed[name] = true;
            }
        }
        visit(Xml.parse(read(xml)));
        for (id in ["lexer","parser","typer","bytecode","vm","embed","memory"]) require(passed.exists(id),"Missing test " + id);
        Sys.println("Verified CTest entries: " + Lambda.count(passed));
    }

    static function build(full:Bool):String {
        checked(["shasum","-a","256","-c","tests/compare/baseline.sha256"]);
        Sys.println("Baseline files OK");
        CheckC17.preflight();
        var stage = temp(), source = stage+"/source", out = stage+"/out";
        FS.createDirectory(source);
        FS.createDirectory(stage+"/home");
        for (input in ["CMakeLists.txt","cmake","include","src","cli","tests/CMakeLists.txt","tests/native","tests/api","tests/cases","tests/cli"]) {
            if (!FS.exists(input)) continue;
            FS.createDirectory(Path.directory(source+"/"+input));
            checked(["cp","-R",input,source+"/"+input]);
        }
        require(checked(["find",source,"-type","l","-print","-quit"])=="","Native build input contains symlinks");
        var env = Sys.environment();
        for (k in ["HAXE_STD_PATH","HAXE_HOME","HAXELIB_PATH","HAXE_SERVER_PORT","CFLAGS","CPPFLAGS","CXXFLAGS","LDFLAGS","CXX"]) env.remove(k);
        env["HOME"] = stage+"/home";
        env["PATH"] = "/usr/bin:/bin:/opt/homebrew/bin:/usr/local/bin";
        env["CC"] = "/usr/bin/cc";
        checked(["cmake","-S","source","-B","out","-G","Unix Makefiles","-DCMAKE_BUILD_TYPE=Debug",
            "-DBUILD_TESTING=ON","-DCMAKE_EXPORT_COMPILE_COMMANDS=ON"],stage,env);
        CheckC17.audit(source,out);
        checked(["cmake","--build","out","--parallel","4"],stage,env);
        var xml = stage+"/ctest.xml";
        var ctest = ["ctest","--test-dir","out","--output-on-failure","--no-tests=error","--timeout","30",
            "--output-junit",xml,"--parallel","4"];
        if (!full) ctest = ctest.concat(["-LE","^language$"]);
        var log = checked(ctest,stage,env);
        Sys.print(log.substr(log.lastIndexOf("100% tests passed")));
        nativeTests(xml);
        for (name in ["hxl","hxl_embed_smoke"]) checked(["/bin/test","-x",out+"/"+name]);
        CheckC17.link(source,out,env);
        Sys.println("Fresh ISO C17 build, CTest and host OK");
        return out+"/hxl";
    }

    public static function mainCommand(args:Array<String>) {
        var requested = args[0] ?? "core";
        require(args.length<=1 && ["core","plus","baseline","all"].contains(requested),"verify [core|plus|baseline|all]");
        var suite = requested=="baseline" ? "all" : requested;
        var hxl = build(requested=="all");
        var seed = Sys.getEnv("HXL_SEED") ?? Std.string(Std.random(0x7fffffff));
        Sys.println("Probe seed " + seed);
        var shared = ["--suite",suite,"--hxl",hxl];
        Conformance.mainCommand(shared.concat(["--seed",seed]));
        Upstream.mainCommand(shared);
        if (requested=="all") {
            var errors = [];
            try Corpus.mainCommand(["--hxl",hxl]) catch (e:Dynamic) errors.push(Std.string(e));
            try Extra.mainCommand(["--hxl",hxl]) catch (e:Dynamic) errors.push(Std.string(e));
            Corpus.mainCommand(["--next"]);
            require(errors.length==0,errors.join("\n"));
        }
        Sys.println("PASS verify " + requested);
    }
}
