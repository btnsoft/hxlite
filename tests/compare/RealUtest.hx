package tests.compare;

import haxe.DynamicAccess;
import haxe.io.Path;
import sys.FileSystem as FS;
import sys.io.File;
import tools.Options;
import tools.Util.*;
using StringTools;

private typedef Inputs = {
    dir:String,
    cases:DynamicAccess<String>,
    flags:Array<String>,
    excluded:DynamicAccess<String>
}

private typedef Totals = DynamicAccess<Int>;

/** Run the offline utest selection, or audit noAssert in a separate instrumented copy. */
class RealUtest {
    static final unit = upstream+"/unit";
    static final utest = ref+"/utest";
    static final baseline = reports + "real_utest.json";
    static final socket = "src/unitstd/sys/net/Socket.unit.hx";

    static function prepare():Inputs {
        var dir = temp(), src = dir+"/src";
        checked(["cp","-R",unit+"/src",src]);
        checked(["cp","-R",utest+"/src",dir+"/lib"]);
        var flags = ["-cp","src","-cp","lib"];
        for (line in lines(read(unit+"/compile-each.hxml"))) {
            if (!line.startsWith("--resource ")) continue;
            var arg = line.substr("--resource ".length).ltrim();
            var name = arg.split("@")[0];
            require(name!="" && name!="." && name!=".." && Path.withoutDirectory(name)==name,"Expected a flat resource path");
            File.copy(unit+"/"+name,dir+"/"+name);
            flags.push("--resource");
            flags.push(arg);
        }
        flags = flags.concat(["--macro","Macro.init()"]);
        save(dir+"/Control.hx","class Control extends utest.Test {\n"
            +"    function testFailure() utest.Assert.equals(1, 2);\n"
            +"    static function main() utest.UTest.run([new Control()]);\n}\n");
        var excluded:DynamicAccess<String> = {
            TestHttp:"network", TestUnspecified:"commented out in TestMain",
            TestDCE:"not interp", TestOverloads:"java or cs"
        };
        for (target in ["CSharp","Java","Lua","Python","HL","Php"]) excluded["Test"+target] = "other target";
        var names:Array<String> = [];
        var cases:DynamicAccess<String> = {};
        function add(name:String, relative:String) {
            require(file(dir+"/"+relative),"Missing test input " + relative);
            if (!cases.exists(name)) names.push(name);
            cases[name] = relative;
        }
        var listed = new Map<String,Bool>();
        ~/new (Test\w+)\(\)/g.map(read(src+"/unit/TestMain.hx"), function(m) {
            var name = m.matched(1);
            listed[name] = true;
            if (!excluded.exists(name)) add("unit."+name,"src/unit/"+name+".hx");
            return "";
        });
        for (name in excluded.keys()) require(listed.exists(name),"Review the TestMain selection: " + name);
        excluded[socket] = "network";
        save(src+"/unit/spec/Expand.hx","package unit.spec;\nclass Expand {\n"
            +"    public static macro function read(path:String):haxe.macro.Expr {\n"
            +"        return unit.UnitBuilder.read(path);\n    }\n}\n");
        var specs = files(src+"/unitstd",".unit.hx");
        for (i in 0...specs.length) {
            var relative = "src/unitstd/"+specs[i];
            if (relative==socket) continue;
            var name = "SpecCase"+i;
            save(src+"/unit/spec/"+name+".hx","package unit.spec;\nimport unit.spec.TestSpecification;\n"
                +"import haxe.macro.Expr;\n"+'class $name extends unit.Test {\n'
                +'    public function test() Expand.read("$relative");\n}\n');
            add("unit.spec."+name,relative);
        }
        for (pkg in ["issues","hxcpp_issues"]) {
            var path = "src/unit/"+pkg+"/";
            for (f in sorted(FS.readDirectory(dir+"/"+path))) if (f.endsWith(".hx"))
                add("unit."+pkg+"."+Path.withoutExtension(f),path+f);
        }
        require(names.length==1194,"Unexpected Haxe 4.3.7 input count: "+names.length);
        var items = [for (name in names) "new "+name+"()"].join(",\n");
        save(dir+"/Core.hx","class Core { static function main() {\nutest.UTest.run(["+items+"]);\n} }\n");
        return {dir:dir,flags:flags,cases:cases,excluded:excluded};
    }

    static function methods(output:Array<String>, cases:DynamicAccess<String>, expected:Int):Totals {
        var start = output.indexOf("results: ALL TESTS OK (success: true)");
        require(start>=0,"Missing utest success marker");
        var active:String = null, sum = 0;
        var observed:Totals = {};
        var pattern = ~/^  ([^:]+): OK (\.+)$/;
        for (line in output.slice(start+1)) {
            if (line=="") continue;
            if (cases.exists(line)) {
                active = line;
                continue;
            }
            require(active!=null && pattern.match(line),"Unexpected utest output " + line.substr(0,120));
            var key = active+"."+pattern.matched(1);
            require(!observed.exists(key),"Repeated test " + key);
            observed[key] = pattern.matched(2).length;
            sum += observed[key];
        }
        require(sum==expected,"Method totals differ from the header");
        return observed;
    }

    static function same<T>(a:DynamicAccess<T>, b:DynamicAccess<T>, context:String) {
        require(a.keys().length==b.keys().length,context+" count differs");
        for (key in a.keys()) require(b.exists(key) && b[key]==a[key],context+" differs at "+key);
    }

    static function execute(inputs:Inputs,hxl:String,reference:Bool,program:String,audit=false):Array<String> {
        var label = reference ? "haxe" : "hxl";
        var prefix = reports + (audit ? "utest-audit/"+label : "real-utest/"+program+"-"+label);
        var r = UtestSupport.execute(inputs.dir,hxl,program,program+".hx",inputs.flags,reference);
        save(prefix+".stdout",r.out);
        save(prefix+".stderr",r.err);
        var output = lines(r.out);
        Sys.println('$label $program exit '+r.code+" counters "+UtestSupport.counters(output));
        if (program=="Control") {
            require(r.code==1 && UtestSupport.counters(output).join(",")=="1,0,0,1,0"
                && output.contains("  testFailure: FAILURE F"),"Expected exactly one failure in "+prefix);
        } else require(r.code==0,"Failed tests, inspect "+prefix+".stdout and .stderr");
        return output;
    }

    static function compare(inputs:Inputs,hxl:String,version:String,record:Bool) {
        for (reference in [true,false]) execute(inputs,hxl,reference,"Control");
        var observed:Totals = null;
        var n = 0;
        for (reference in [true,false]) {
            var output = execute(inputs,hxl,reference,"Core");
            n = UtestSupport.successes(output);
            var found = methods(output,inputs.cases,n);
            if (reference) observed = found; else same(observed,found,"Method or assertion");
        }
        var active = new Map<String,Bool>();
        for (name in observed.keys()) active[name.substring(0,name.lastIndexOf("."))] = true;
        var inactive = sorted(inputs.cases.keys().filter(name -> !active.exists(name)));
        Sys.println(inputs.cases.keys().length+" inputs, "+inactive.length+" without reported methods, "
            +observed.keys().length+" methods, "+n+" successful assertions per compiler");
        if (record) writeJson(baseline,{utc:utc(),haxe:References.lock.version,hxl_sha256:digest(hxl),utest:version,
            flags:inputs.flags,excluded:inputs.excluded,negative_control_failures:1,inputs:inputs.cases,
            without_methods:inactive,assertions:n,methods:observed});
    }

    static function audit(inputs:Inputs,hxl:String,record:Bool) {
        require(file(baseline),"Run tests.compare.RealUtest --record before auditing");
        var data = json(baseline);
        require(data.hxl_sha256==digest(hxl),"Run tests.compare.RealUtest --record with this binary first");
        same(inputs.cases,data.inputs,"Input selection");
        var flags:Array<String> = data.flags;
        require(flags.length==inputs.flags.length,"Flags changed");
        for (i in 0...flags.length) require(flags[i]==inputs.flags[i],"Flags changed at position "+i);
        var test = inputs.dir+"/src/unit/Test.hx";
        var original = read(test), hook = "function noAssert(?pos:haxe.PosInfos) {";
        require(original.split(hook).length==2 && original.contains(hook+"\n\t\tt(true, pos);"),"Review upstream noAssert implementation");
        var marker = "NOASSERT|";
        var line = 'Sys.println("NOASSERT|" + pos.className + "." + pos.methodName);';
        save(test,original.replace(hook,hook+"\n\t\t"+line));
        var hits:Totals = null;
        for (reference in [true,false]) {
            var output = execute(inputs,hxl,reference,"Core",true);
            var n = UtestSupport.successes(output);
            require(n==data.assertions,"Instrumentation changed the assertion count");
            same(methods(output,inputs.cases,n),data.methods,"Instrumented method");
            var calls:Totals = {};
            for (s in output) if (s.startsWith(marker)) {
                var key = s.substr(marker.length);
                calls[key] = (calls[key] ?? 0)+1;
            }
            if (reference) hits = calls; else same(hits,calls,"noAssert calls");
        }
        var total = 0;
        for (name in hits.keys()) total += hits[name];
        require(total>0,"Missing noAssert calls");
        Sys.println(total+" of "+data.assertions+" successes came through noAssert, including "
            +(hits["unit.Test.unspec"] ?? 0)+" in unspec");
        if (record) writeJson(reports + "utest_audit.json",{run_utc:data.utc,hxl_sha256:data.hxl_sha256,
            utest_successes:data.assertions,noAssert:total,other_successes:data.assertions-total,callers:hits});
    }

    static function command(args:Array<String>) {
        var opts = new Options(args,["audit","record"],["hxl"]);
        var hxl = binary(opts.get("hxl","build/hxl"));
        References.check();
        var version:String = json(utest+"/haxelib.json").version;
        require(version=="1.13.2","Unexpected utest version " + version);
        var inputs = prepare();
        if (opts.has("audit")) audit(inputs,hxl,opts.has("record"));
        else compare(inputs,hxl,version,opts.has("record"));
    }

    static function main() cli(command);
}
