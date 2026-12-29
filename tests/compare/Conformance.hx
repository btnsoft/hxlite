package tests.compare;

import haxe.Json;
import haxe.io.Bytes;
import haxe.io.Path;
import sys.FileSystem as FS;
import sys.io.File;
import tools.Options;
import tools.Util.*;
import tools.Util.Result;
using StringTools;

class Conformance {
    // Read the same named programs and expectations used by CTest.
    public static function cases(baseline:Bool, edges = false):Array<Dynamic> {
        var root = "tests/cases", rows:Array<Dynamic> = [];
        var seen = new Map<String,Bool>();
        for (topic in sorted(FS.readDirectory(root))) {
            var dir = root + "/" + topic;
            if (!FS.isDirectory(dir)) continue;
            var catalog = json(dir + "/cases.json");
            var ids = sorted(Reflect.fields(catalog));
            var entries = sorted([for (p in FS.readDirectory(dir)) if (p.endsWith(".hx")) p.substr(0,-3)]);
            require(ids.length > 0 && ids.join("/") == entries.join("/"),"Sources and cases.json disagree in " + dir);
            for (id in ids) {
                require(~/^[a-z][a-z0-9_]*$/.match(id) && !seen.exists(id),"Invalid or duplicate test " + id);
                seen[id] = true;
                var row:Dynamic = Reflect.field(catalog,id);
                if (edges) {
                    if (row.edge != true) continue;
                } else if (baseline ? row.suite == null : row.source == null) continue;
                row.id = id;
                row.base = dir + "/" + id;
                var kinds = ["error","stdout","output"].filter(key -> Reflect.hasField(row,key));
                require(kinds.length == 1,"Expected one outcome for " + id);
                if (row.output != null) {
                    require(row.output == id + ".out","Invalid output file for " + id);
                    row.stdout = read(row.base + ".out");
                }
                rows.push(row);
            }
        }
        rows.sort((a,b) -> Reflect.compare(a.id,b.id));
        return rows;
    }

    public static function sources(base:String):Map<String,Bytes> {
        var data = ["Main.hx" => File.getBytes(base + ".hx")];
        if (FS.isDirectory(base))
            for (p in files(base,".hx")) {
                require(p != "Main.hx","Duplicate Main.hx in " + base);
                data[p] = File.getBytes(base + "/" + p);
            }
        return data;
    }

    public static function execute(dir:String, ?hxl:String, action = "check", main = "Main"):Result {
        var args = hxl == null ? [oracle, "-cp", ".", "-main", main, "--interp"] : [hxl, action, main+".hx"];
        if (hxl == null && action == "check") args.push("--no-output");
        return run(args, dir, isolated(dir, hxl == null), 10);
    }

    public static function rejection(err:String, name:String, line:Int, code:String):Bool {
        var prefix = name + ":" + line + ":";
        if (!err.startsWith(prefix)) return false;
        var col = ~/^[1-9]\d*: /;
        if (!col.match(err.substr(prefix.length))) return false;
        var message = "error[" + code + "] ";
        return col.matchedRight().startsWith(message) && col.matchedRight().split("\n")[0].length > message.length;
    }

    public static function exercise(row:Dynamic, data:Map<String,Bytes>, ?hxl:String) {
        var dir = temp();
        for (p => bytes in data) {
            FS.createDirectory(Path.directory(dir + "/" + p));
            File.saveBytes(dir + "/" + p, bytes);
        }
        for (action in ["check","run"]) {
            var r = execute(dir, hxl, action);
            var problem:Dynamic = row.error;
            var ok:Bool;
            var want:String;
            if (problem == null) {
                want = action == "check" ? "" : row.stdout;
                ok = r.code == 0 && r.err == "" && r.out == want;
            } else {
                want = 'reject ' + problem.code + ' line ' + problem.line + ', exit 1, no stdout';
                ok = r.code == 1 && r.out == "";
                if (hxl == null) {
                    var where = ~/^Main\.hx:(\d+): characters? \d+(?:-\d+)? : (.*)/;
                    ok = ok && where.match(r.err) && where.matched(1) == Std.string(problem.line)
                        && where.matched(2) == problem.haxe;
                } else ok = ok && rejection(r.err,"Main.hx",problem.line,problem.code);
            }
            require(ok, action + ": expected " + Json.stringify(want) + ", exit " + r.code
                + " stdout=" + r.out.substr(0,200) + " stderr=" + r.err.substr(0,500));
        }
    }

    static function probe(seed:Int, hxl:String) {
        var gen = new ProbeRandom(seed);
        var body = ["class Main {", "  static function main() {"];
        for (i in 0...24) {
            var a = gen.int(64)+2, b = gen.int(64)+2, c = gen.int(64)+2;
            var expression = ['$a * $b % $c', '$a | $b & $c', '$a - $b - $c',
                '($b - $c) * $a + $i', '$a + $b * $c', '-$a + $b - $c'][gen.int(6)];
            body.push('    Sys.println($expression);');
        }
        var code = body.join("\n") + "\n  }\n}\n";
        var dir = temp();
        save(dir + "/Main.hx",code);
        var r = execute(dir,null,"run");
        require(r.code == 0 && r.err == "" && lines(r.out).length == 24,"Reference probe failed: " + r.err);
        if (hxl != null) exercise({stdout:r.out}, ["Main.hx"=>Bytes.ofString(code)], hxl);
    }

    public static function mainCommand(args:Array<String>) {
        var opt = new Options(args,["reference-only","hxl-only"],["hxl","case","suite","seed"]);
        opt.exclusive(["reference-only","hxl-only"]);
        require(!(opt.has("hxl-only") && opt.has("seed")), "--seed needs the reference compiler");
        var hxl = opt.has("reference-only") ? null : binary(opt.get("hxl","build/hxl"));
        var mode = hxl == null ? "reference" : opt.has("hxl-only") ? "hxl" : "compare";
        if (mode != "hxl") References.check();
        var tiers = ["core","plus","extended","all"];
        var suite = opt.choose("suite","all",tiers);
        var rows = cases(true);
        require(rows.length == 44 && count(rows,"suite","core")==20 && count(rows,"suite","plus")==12
            && count(rows,"suite","extended")==12, "Unexpected baseline fixture count");
        var wanted = opt.all("case");
        rows = rows.filter(r -> tiers.indexOf(r.suite) <= tiers.indexOf(suite) && (wanted.length == 0 || wanted.contains(r.id)));
        for (id in wanted) require(count(rows,"id",id) == 1, "Unknown case in suite: " + id);
        var results:Array<Dynamic> = [];
        for (r in rows) {
            var data = sources(r.base);
            var outcome:Dynamic = {suite:r.suite, pass:true};
            Reflect.setField(outcome,"case",r.id);
            var phase = "reference";
            try {
                if (mode != "hxl") exercise(r,data);
                phase = "hxl";
                if (hxl != null) exercise(r,data,hxl);
            } catch (e:Dynamic) {
                outcome.pass = false;
                outcome.detail = phase + ": " + Std.string(e);
            }
            display(outcome.pass,r.id,outcome.detail);
            results.push(outcome);
        }
        var seed:Null<Int> = opt.has("seed") ? opt.integer("seed",0) : null;
        var problem:String = null;
        if (seed != null) {
            try probe(seed,hxl) catch (e:Dynamic) problem = Std.string(e);
            display(problem == null, '$mode probe (24 expressions, seed=$seed)',problem);
        }
        var passed = count(results,"pass",true);
        var dst = reports + mode + "-" + (wanted.length > 0 ? "filtered" : suite) + ".json";
        writeJson(dst,{utc:utc(),mode:mode,selection:suite,passed:passed,total:rows.length,seed:seed,probe_error:problem,results:results});
        Sys.println(mode + " " + passed + "/" + rows.length + " fixtures | " + dst);
        require(passed == rows.length && problem == null,"Conformance failed");
    }
}

/** MT19937 with the original integer-seed and rejection-sampling rules, for replaying saved probes. */
private class ProbeRandom {
    final state:Array<Int> = [];
    var at = 624;
    public function new(seed:Int) {
        state[0] = 19650218;
        for (i in 1...624) state[i] = 1812433253 * (state[i-1] ^ (state[i-1] >>> 30)) + i;
        var i = 1;
        for (pass in 0...2) {
            for (_ in 0...(624-pass)) {
                var v = state[i-1];
                state[i] = (state[i] ^ ((v ^ (v >>> 30)) * (pass == 0 ? 1664525 : 1566083941)))
                    + (pass == 0 ? (seed < 0 ? -seed : seed) : -i);
                if (++i == 624) {state[0] = state[623]; i = 1;}
            }
        }
        state[0] = 0x80000000;
    }
    function next():Int {
        if (at == 624) {
            for (i in 0...624) {
                var x = (state[i] & 0x80000000) | (state[(i+1)%624] & 0x7fffffff);
                state[i] = state[(i+397)%624] ^ (x >>> 1) ^ ((x & 1) == 1 ? 0x9908b0df : 0);
            }
            at = 0;
        }
        var x = state[at++];
        x ^= x >>> 11;
        x ^= (x << 7) & 0x9d2c5680;
        x ^= (x << 15) & 0xefc60000;
        return x ^ (x >>> 18);
    }
    public function int(bound:Int):Int {
        var v:Int;
        do v = next() >>> (bound == 64 ? 25 : 29) while (v >= bound);
        return v;
    }
}
