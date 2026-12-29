package tests.compare;

import haxe.io.Path;
import sys.FileSystem as FS;
import sys.io.File;
import tools.Options;
import tools.Util.*;
import tools.Util.Result;
using StringTools;

/** Compare the same edge cases as CTest without changing the local expectations. */
class Edges {
    static function execute(row:Dynamic, ?hxl:String):Result {
        var dir = temp();
        if (row.subdir != null) FS.createDirectory(dir + "/" + row.subdir);
        for (path => bytes in Conformance.sources(row.base)) {
            FS.createDirectory(Path.directory(dir + "/" + path));
            File.saveBytes(dir + "/" + path, bytes);
        }
        var args = hxl == null ? [oracle, "--interp", "--main", "Main"] : [hxl, "run"];
        if (row.args != null) args = args.concat(row.args);
        if (hxl != null) args.push("Main.hx");
        var env = isolated(dir, hxl == null);
        env["TZ"] = "UTC0";
        var result = run(args, dir, env, 15);
        require(result.code == 0 || result.code == 1, row.id + " exited " + result.code);
        return result;
    }

    static function location(err:String):String {
        var pos = ~/^(\S+\.hx:\d+):/m;
        return pos.match(err) ? pos.matched(1) : "";
    }

    // Only the installation directory varies between machines. Keep every frame and line.
    static function relativeDiagnostic(text:String):String {
        var prefix = ref + "/osx/std/";
        return [for (line in text.split("\n"))
            line.startsWith(prefix) ? line.substr(prefix.length) : line].join("\n");
    }

    static function validatePolicy(row:Dynamic) {
        var policy = row.intentional;
        if (policy == null) return;
        var output = Std.isOfType(policy.haxe_stdout, String) && policy.haxe_stderr == null
            && row.exit == null && row.stderr == null;
        var diagnostic = Std.isOfType(policy.haxe_stderr, String) && policy.haxe_stdout == null
            && row.exit == 1 && Std.isOfType(row.stderr, String) && row.stderr.length > 0;
        require(row.stdout != null && (output || diagnostic)
            && Std.isOfType(policy.reason, String) && policy.reason.length > 0,
            "Invalid intentional difference for " + row.id);
    }

    public static function compare(row:Dynamic, ref:Result, got:Result):String {
        var policy = row.intentional;
        if (policy != null) {
            // Matching an old Haxe result must never hide a local regression.
            if (got.code != (row.exit ?? 0) || got.err != (row.stderr ?? "") || got.out != row.stdout)
                return "regression";
            if (ref.code == 0 && ref.err != "") return "diagnostic";
        }
        if (ref.code != got.code) return ref.code == 0 ? "refused" : "accepted";
        if (ref.out != got.out) {
            if (policy != null && ref.out == policy.haxe_stdout) return "intentional";
            return "output";
        }
        if (ref.code == 0) return "same";
        if (policy != null) {
            var diagnostic = relativeDiagnostic(ref.err);
            if (diagnostic == got.err) return "same-place";
            return diagnostic == policy.haxe_stderr ? "intentional" : "diagnostic";
        }
        return location(ref.err) == location(got.err) ? "same-place" : "place";
    }

    public static function mainCommand(args:Array<String>) {
        var opt = new Options(args, [], ["hxl", "case"]);
        var hxl = binary(opt.get("hxl", "build/hxl"));
        var rows = Conformance.cases(false, true);
        if (opt.has("case")) rows = rows.filter(r -> r.id == opt.get("case"));
        require(rows.length > 0, "No matching edge cases");
        References.check();
        var matches = 0;
        var intentional = [];
        var differences = [];
        var lines = [];
        for (row in rows) {
            validatePolicy(row);
            var ref = execute(row), got = execute(row, hxl);
            var state = compare(row, ref, got);
            switch state {
                case "same", "same-place": matches++;
                case "intentional": intentional.push(row.id + "  " + row.intentional.reason);
                default: differences.push(state + "  " + row.id);
            }
            lines.push([state, row.id, location(ref.err), location(got.err)].join("\t"));
        }
        var path = reports + (opt.has("case") ? "edges-filtered.tsv" : "edges.tsv");
        save(path, lines.join("\n") + "\n");
        if (intentional.length > 0) Sys.println("Intentional differences\n  " + intentional.join("\n  "));
        if (differences.length > 0) Sys.println("Other differences\n  " + differences.join("\n  "));
        Sys.println(rows.length + " total | " + matches + " matched | " + intentional.length
            + " intentional | " + differences.length + " other differences");
        Sys.println("Report in " + path);
    }
}
