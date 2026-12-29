package tests.compare;

import tools.Options;
import tools.Util.*;
using StringTools;

class UpstreamEntry {
    // Read only the options required by these checks, never upstream target or -cmd directives.
    static function flags(dir:String, unit:Bool):Array<String> {
        var options = ["-cp",ref+"/utest/src"];
        if (unit) options = ["-cp","src"].concat(options);
        var allowed = unit ? ["--resource","--macro","-D"] : ["--macro"];
        for (line in lines(read(dir+(unit ? "/compile-each.hxml" : "/compile.hxml")))) {
            var space = line.indexOf(" ");
            if (space<1 || !allowed.contains(line.substr(0,space))) continue;
            options.push(line.substr(0,space));
            options.push(line.substr(space+1));
        }
        return options;
    }

    static function compare(name:String, hxl:String, check = false) {
        var unit = name=="unit";
        var src = upstream + (unit ? "/unit" : "/misc/resolution/projects/"+name);
        var options = flags(src,unit);
        var expected = 0;
        for (reference in [true,false]) {
            var dir = temp()+"/project";
            checked(["cp","-R",src,dir]);
            var r = UtestSupport.execute(dir,hxl,unit ? "unit.TestMain" : "Main",
                unit ? "src/unit/TestMain.hx" : "Main.hx",options,reference,check);
            var label = name+" "+(reference ? "haxe" : "hxl")+" "+(check ? "check" : "run");
            require(r.code==0,label+" exit "+r.code+"\n"+r.out.substr(-1600)+"\n"+r.err.substr(0,700));
            if (check) {
                display(true,label);
                continue;
            }
            var n = UtestSupport.successes(lines(r.out));
            if (reference) expected = n;
            else require(n==expected,label+" has "+n+" assertions, expected "+expected);
            display(true,label+" "+n+" assertions");
        }
    }

    static function compareAll(args:Array<String>) {
        var opts = new Options(args,["run-unit"],["hxl"]);
        References.check();
        var hxl = binary(opts.get("hxl","build/hxl"));
        var failures = [];
        function test(name:String, check = false) {
            try compare(name,hxl,check) catch (e:Dynamic) failures.push(name+": "+Std.string(e));
        }
        test("unit",true);
        for (name in ["Issue9367","modulestatics","spec"]) test(name);
        if (opts.has("run-unit")) test("unit");
        require(failures.length==0,failures.join("\n"));
    }

    static function main() cli(compareAll);
}
