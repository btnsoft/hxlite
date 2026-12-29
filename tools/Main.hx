package tools;

import tests.compare.Conformance;
import tests.compare.Corpus;
import tests.compare.Edges;
import tests.compare.Extra;
import tests.compare.Official;
import tests.compare.References;
import tests.compare.ShaProfile;
import tests.compare.Upstream;

/** haxe --run tools.Main <command> [options], from the project root. */
class Main {
    static final commands:Array<{usage:String,call:Array<String>->Void}> = [
        {usage:"verify [core|plus|baseline|all]", call:Verify.mainCommand},
        {usage:"check_c17 [--audit SOURCE BUILD | --link SOURCE BUILD]", call:CheckC17.mainCommand},
        {usage:"amalgamate [--out DIR] [--check]", call:Amalgamate.mainCommand},
        {usage:"dist_test [--opt O2]", call:DistTest.mainCommand},
        {usage:"bench [--runs N] [--out FILE]", call:Bench.mainCommand},
        {usage:"references [--fetch]", call:References.mainCommand},
        {usage:"conformance [--hxl FILE] [--reference-only|--hxl-only] [--suite core|plus|extended|all] [--case ID ...] [--seed N]", call:Conformance.mainCommand},
        {usage:"upstream [--hxl FILE] [--suite core|plus|all] [--case ID] [--list]", call:Upstream.mainCommand},
        {usage:"corpus (--status|--next|--reference-only|--hxl FILE) [--batch N|--case ID] [--suite NAME] [--state STATE] [--limit N]", call:Corpus.mainCommand},
        {usage:"extra (--reference-only|--hxl FILE) [--case ID]", call:Extra.mainCommand},
        {usage:"edges [--hxl FILE] [--case ID]", call:Edges.mainCommand},
        {usage:"official [--suite all|unit|null|null-js|optimization|threads]", call:Official.mainCommand},
        {usage:"gen_unicode (CASE SCRIPTS | --probe) [--out FILE]", call:GenUnicode.mainCommand},
        {usage:"haxe437_sha [--std DIR] [--out DIR]", call:ShaProfile.mainCommand}
    ];

    static function dispatch(args:Array<String>) {
        var name = args.shift();
        if (name==null || ["help","--help","-h"].contains(name)) {
            Sys.println("haxe --run tools.Main <command> [options]");
            for (cmd in commands) Sys.println("  " + cmd.usage);
            return;
        }
        for (cmd in commands) if (cmd.usage.split(" ")[0]==name) {
            if (args.length==1 && ["--help","-h"].contains(args[0])) Sys.println(cmd.usage);
            else cmd.call(args);
            return;
        }
        throw "Unknown command " + name;
    }

    static function main() cli(dispatch);
}
