package tests.compare;

import sys.FileSystem;
import tools.CSource;
import tools.Options;
import tools.Util;
using StringTools;

/** Regression checks for the Haxe tool runner. No external Haxe checkout or hxl build required. */
class ToolChecks {
    static function intentionalDifferences() {
        var row = {stdout:"expected", intentional:{haxe_stdout:"old", reason:"Example"}};
        var local = {code:0, out:"expected", err:""};
        var reference = {code:0, out:"old", err:""};
        var changed = {code:0, out:"changed", err:""};
        var warning = {code:0, out:"expected", err:"warning"};
        var failure = {code:1, out:"expected", err:""};
        Util.require(Edges.compare(row, reference, local) == "intentional", "Missed documented difference");
        Util.require(Edges.compare(row, local, local) == "same", "Upstream now matches");
        Util.require(Edges.compare(row, changed, local) == "output", "Unexpected Haxe output was ignored");
        Util.require(Edges.compare({stdout:"expected"}, reference, local) == "output", "Unlisted difference was ignored");
        for (bad in [changed, reference, warning, failure])
            Util.require(Edges.compare(row, reference, bad) == "regression", "Unexpected hxlite result was ignored");

        var caller = "Main.hx:2: Called from here\n";
        var expected = "haxe/io/Path.hx:16: Uncaught exception Null Access\n" + caller;
        var upstream = "haxe/io/Path.hx:83: characters 12-16 : Uncaught exception Null Access\n" + caller;
        var diagnostic = {stdout:"", exit:1, stderr:expected, intentional:{haxe_stderr:upstream, reason:"Example"}};
        function error(text:String) return {code:1, out:"", err:text};
        var haxe = error(Util.ref + "/osx/std/" + upstream);
        Util.require(Edges.compare(diagnostic, haxe, error(expected)) == "intentional", "Missed source difference");
        for (bad in ["Path.hx", "Null Access", caller]) {
            Util.require(Edges.compare(diagnostic, haxe, error(expected.replace(bad, ""))) == "regression",
                "A local error changed without notice");
            Util.require(Edges.compare(diagnostic, error(upstream.replace(bad, "")), error(expected)) == "diagnostic",
                "A reference error changed without notice");
        }
    }

    static function checks() {
        intentionalDifferences();
        var dir = Util.temp() + "/a 'quoted' directory";
        FileSystem.createDirectory(dir);
        var value = "üç 'a b' $HOME ; *";
        var env = ["PATH"=>"/usr/bin:/bin","TEST_VALUE"=>value];
        var argv = Util.run(["/usr/bin/printf","%s",value],dir,env);
        Util.require(argv.code==0 && argv.out==value && argv.err=="","Argument was reinterpreted");
        var variables = Util.checked(["/usr/bin/env"],dir,env);
        Util.require(Util.lines(variables).length==2 && variables.contains("TEST_VALUE="+value),"Environment leak");
        Util.require(FileSystem.fullPath(Util.checked(["/bin/pwd"],dir).trim())==FileSystem.fullPath(dir),"Wrong cwd");

        var missing = Util.run(["/bin/ls","not-present"],dir);
        Util.require(missing.code!=0 && missing.err.contains("not-present") && missing.out=="","Missing stderr or exit code");
        var merged = Util.run(["/bin/ls","not-present"],dir,null,5,true);
        Util.require(merged.err=="" && merged.out==missing.err,"Merged streams differ");

        var start = haxe.Timer.stamp(), expired = false;
        try Util.run(["/bin/sleep","5"],dir,null,1)
        catch (e:Dynamic) expired = Std.string(e).startsWith("Timeout after 1s");
        var elapsed = haxe.Timer.stamp()-start;
        Util.require(expired && elapsed>=0.8 && elapsed<4,"Timeout failed at "+elapsed+"s");
        Util.require(Util.checked(["/usr/bin/printf","ready"])=="ready","Runner did not recover after timeout");

        var options = new Options(["--case","one","--case=two","--limit","3"],[],["case","limit"]);
        Util.require(options.all("case").join(",")=="one,two" && options.integer("limit",0)==3,"Repeated flags or integer parsing failed");
        var valid = "Main.hx:12:3: error[TYPE] rejected";
        Util.require(Conformance.rejection(valid,"Main.hx",12,"TYPE"),"Missed diagnostic");
        for (bad in [valid.replace("12:3","11:3"),valid.replace("12:3","12:0"),valid.replace("[TYPE]","[OTHER]")])
            Util.require(!Conformance.rejection(bad,"Main.hx",12,"TYPE"),"Accepted incorrect diagnostic");

        var buf = new StringBuf();
        new CSource("int f(int x) { return obj->x + x; }\n",true)
            .write(buf,["x"=>"x_unit"],new Map(),false,()->"");
        Util.require(buf.toString().trim()=="static int f(int x_unit) { return obj->x + x_unit; }","C identifier or field rewrite failed");
        Sys.println("PASS tool checks, including timeout at "+Math.round(elapsed*1000)+" ms");
    }

    static function main() {
        try checks() catch (e:Dynamic) {
            Util.cleanup();
            throw e;
        }
        Util.cleanup();
    }
}
