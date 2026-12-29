package tests.compare;

import haxe.Json;
import haxe.io.Path;
import sys.FileSystem as FS;
import sys.io.File;
import tools.Options;
import tools.Util.*;
using StringTools;

typedef Entry = {suite:String,kind:String,path:String}

class Corpus {
    static final states = ["adapted","partial","blocked","support","target"];
    static final order = ["unit","misc","nullsafety","optimization","sys","threads","threads-old",
        "display","server","sourcemaps","benchs","docgen","echoServer","runci","_root"];
    static var cases:Array<Dynamic>;

    public static function verifyTree():Array<Entry> {
        cases = json("tests/compare/repo_checks.json");
        var index = lines(read("tests/compare/tree.tsv"));
        require(index.shift() == "suite\tkind\tsha256\tpath","Unexpected tree.tsv header");
        var entries:Array<Entry> = [];
        var hashes = new StringBuf();
        for (line in index) {
            var fields = line.split("\t");
            require(fields.length == 4 && ~/^[a-f0-9]{64}$/.match(fields[2]), "Invalid tree entry " + line);
            entries.push({suite:fields[0],kind:fields[1],path:fields[3]});
            hashes.add(fields[2] + "  " + fields[3] + "\n");
        }
        var actual = files(upstream);
        var expected = sorted([for (e in entries) e.path]);
        require(expected.length==4065 && actual.length == expected.length,"Unexpected upstream inventory size");
        for (i in 0...actual.length) require(actual[i] == expected[i],"Inventory differs at " + actual[i] + " / " + expected[i]);
        var list = temp() + "/inventory.sha256";
        save(list,hashes.toString());
        checked(["shasum","-a","256","--quiet","-c",list],upstream);
        var paths = [for (r in cases) Std.string(r.path)=>true];
        require(cases.length==256 && Lambda.count(paths)==256 && count(cases,"reject",true)==224,"Invalid additional case list");
        return entries;
    }

    static function exercise(row:Dynamic, ?hxl:String) {
        var base = upstream + "/" + row.root;
        var dir = temp();
        for (p in files(base,".hx")) {
            FS.createDirectory(Path.directory(dir+"/"+p));
            File.copy(base+"/"+p,dir+"/"+p);
        }
        var r = Conformance.execute(dir,hxl,"check",row.main);
        var ok = if (!row.reject) r.code == 0 && r.out == "" && r.err == "";
            else r.code == 1 && r.out == "" && (hxl == null
                ? r.err.trim() == read(upstream + "/" + row.path + ".stderr").trim()
                : Conformance.rejection(r.err.trim(),row.file,row.line,row.code));
        require(ok, "exit=" + r.code + " stderr=" + r.err.substr(0,400) + " stdout=" + r.out.substr(0,160));
    }

    static function compare(opt:Options) {
        References.check();
        var hxl = opt.has("hxl") ? binary(opt.get("hxl")) : null;
        var rows = cases;
        var name = "all";
        if (opt.has("case")) {
            name = opt.get("case");
            rows = rows.filter(r -> r.id == name);
            require(rows.length > 0,"Unknown case");
        } else if (opt.has("batch")) {
            var batch = opt.integer("batch",1);
            require(batch>=1 && batch<=16,"--batch must be 1..16");
            name = "batch"+two(batch);
            rows = rows.slice((batch-1)*16,batch*16);
        }
        var mode = hxl==null ? "reference" : "compare";
        var dst = reports + 'repo-$mode-$name.json';
        var results:Array<Dynamic> = [];
        var report = {utc:utc(),mode:mode,compiler:digest(hxl ?? oracle),total:rows.length,complete:false,passed:0,results:results};
        for (row in rows) {
            var entry:Dynamic = Reflect.copy(row);
            entry.status = "reference-error";
            try {
                exercise(row);
                if (hxl != null) {
                    entry.status = "mismatch";
                    exercise(row,hxl);
                }
                entry.status = hxl==null ? "reference-ok" : "match";
                report.passed++;
            } catch (e:Dynamic) {
                entry.detail = Std.string(e);
                Sys.println([entry.status,row.id,row.path,row.code ?? "accept",entry.detail].join(" "));
            }
            results.push(entry);
            report.complete = results.length == rows.length;
            if (report.complete || results.length % 16 == 0) {
                writeJson(dst,report);
                Sys.println(mode + " " + report.passed + " passed, " + results.length + "/" + rows.length + " checked");
            }
        }
        Sys.println(dst);
        require(report.passed==rows.length,"Repository comparison failed");
    }

    static function priority(e:Entry):Int {
        var i = order.indexOf(e.suite);
        return (i<0 ? 100 : i)*2 + (e.path.startsWith("unit/src/unit/Test") || e.path.startsWith("unit/src/unitstd/") ? 0 : 1);
    }
    static function counts(values:Array<String>):String {
        var sums = new Map<String,Int>();
        var keys = [];
        for (v in values) {
            if (!sums.exists(v)) {sums[v]=0; keys.push(v);}
            sums[v]++;
        }
        return "{" + [for (k in keys) "'" + k + "': " + sums[k]].join(", ") + "}";
    }
    static function queue(entries:Array<Entry>, opt:Options) {
        var work = [for (e in entries) if (e.kind=="source" || e.kind=="driver") e.path=>e];
        var reviewed = new Map<String,Dynamic>();
        var ledger = reports + "review.jsonl";
        if (file(ledger)) for (line in lines(read(ledger))) {
            var row:Dynamic = Json.parse(line);
            require(work.exists(row.path) && states.contains(row.state),"Bad review row " + line.substr(0,140));
            var evidence:String = row.evidence;
            var reason:String = row.reason;
            require(reason.trim() != "" && evidence.trim() != "" && file(evidence)
                && FS.fullPath(evidence).startsWith(root+"/"),"Missing evidence " + evidence);
            reviewed[row.path] = row;
        }
        var items = [for (e in work) if (!opt.has("suite") || e.suite == opt.get("suite")) e];
        require(items.length>0,"No source or driver in that suite");
        items.sort((a,b) -> priority(a)==priority(b) ? Reflect.compare(a.path,b.path) : priority(a)-priority(b));
        function state(p:String):String return reviewed.exists(p) ? reviewed[p].state : "open";
        Sys.println("File inventory (not test counts): " + entries.length + " " + counts([for (e in entries) e.kind]));
        Sys.println("Review states: " + counts([for (e in items) state(e.path)]));
        if (opt.has("status")) {
            for (suite in order) {
                var group = items.filter(e -> e.suite == suite);
                if (group.length == 0) continue;
                var pending = group.filter(e -> !reviewed.exists(e.path)).length;
                Sys.println(suite.rpad(" ",14)+" "+Std.string(pending).lpad(" ",4)+"/"+Std.string(group.length).lpad(" ",4)+" unreviewed");
            }
        } else {
            var selected = opt.choose("state","open",states.concat(["open"]));
            var shown = 0;
            for (e in items) if (state(e.path) == selected) {
                Sys.println(e.path+" "+(reviewed.exists(e.path) ? reviewed[e.path].reason : ""));
                if (++shown == opt.integer("limit",8)) break;
            }
            if (shown==0) Sys.println("No entries in this view. Review partial/blocked items and add new differential tests.");
        }
    }

    public static function mainCommand(args:Array<String>) {
        var opt = new Options(args,["status","next","reference-only"],["hxl","case","batch","suite","state","limit"]);
        opt.exclusive(["status","next","reference-only","hxl"],true);
        opt.exclusive(["batch","case"]);
        var entries = verifyTree();
        if (opt.has("status") || opt.has("next")) {
            require(!opt.has("batch") && !opt.has("case") && opt.integer("limit",8)>0, "Invalid queue selection");
            queue(entries,opt);
        } else {
            require(!opt.has("suite") && opt.get("state","open")=="open","--suite and --state only apply to review entries");
            compare(opt);
        }
    }
}
