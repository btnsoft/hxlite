package tests.compare;

import tools.Util.*;
import tools.Util.Result;
using StringTools;

/** Run the same utest project with each compiler. Only the reference process sees the SDK. */
class UtestSupport {
    public static function execute(dir:String, hxl:String, main:String, source:String, flags:Array<String>,
            reference:Bool, check = false):Result {
        var env = Sys.environment();
        env.remove("HAXE_SERVER_PORT");
        var cmd:Array<String>;
        if (reference) {
            env["HAXE_STD_PATH"] = ref+"/osx/std";
            cmd = [oracle,"--interp","-main",main].concat(flags);
            if (check) cmd.push("--no-output");
        } else {
            env.remove("HAXE_STD_PATH");
            cmd = [hxl,check ? "check" : "run"].concat(flags).concat([source]);
        }
        return run(cmd,dir,env,90);
    }

    // The spelling "assertations" is part of utest 1.13.2's text output.
    public static function counters(output:Array<String>):Array<Int> {
        var names = ["assertations","successes","errors","failures","warnings"];
        var result = new Map<String,Int>();
        var pattern = ~/^(assertations|successes|errors|failures|warnings): (\d+)$/;
        for (line in output) if (pattern.match(line)) {
            var key = pattern.matched(1);
            require(!result.exists(key),"Duplicate utest counter " + key);
            result[key] = Std.parseInt(pattern.matched(2));
        }
        for (key in names) require(result.exists(key),"Missing utest counter " + key);
        return [for (key in names) result[key]];
    }

    public static function successes(output:Array<String>):Int {
        var counts = counters(output);
        require(output.contains("results: ALL TESTS OK (success: true)") && counts[0]>0 && counts[1]==counts[0]
            && counts[2]==0 && counts[3]==0 && counts[4]==0,"Unexpected utest result " + counts);
        return counts[0];
    }
}
