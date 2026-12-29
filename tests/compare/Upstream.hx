package tests.compare;

import haxe.Json;
import haxe.io.Bytes;
import sys.io.File;
import tools.Options;
import tools.Util.*;
using StringTools;

private typedef Sample = {row:Dynamic, data:Bytes}

class Upstream {
    static function source(rel:String, hash:String):Bytes {
        var p = upstream + "/" + rel;
        require(digest(p) == hash,"Changed upstream file " + rel);
        return File.getBytes(p);
    }
    static function assertion(line:String):{expr:String, expected:String} {
        var re = ~/^(eq|feq|t|f)\((.*)\);$/;
        require(re.match(line.trim()), "Unrecognized assertion " + line);
        var op = re.matched(1), body = re.matched(2);
        if (op == "t" || op == "f") return {expr:body.trim(), expected:op == "t" ? "true" : "false"};
        var comma = body.lastIndexOf(",");
        require(comma > 0, "Missing second operand");
        var s = body.substr(comma+1).trim();
        var expected:String;
        if (s.startsWith('"')) expected = Json.parse(s);
        else if (op == "feq" || s.contains(".")) expected = Std.string(Std.parseFloat(s));
        else expected = Std.string(Std.parseInt(s));
        return {expr:body.substr(0,comma).trim(), expected:expected};
    }
    static function catalog(suite:String):Array<Sample> {
        var text = read("tests/compare/upstream.json");
        var manifest:Dynamic = Json.parse(text);
        // Reflect.fields is unordered. Follow the checked-in manifest so saved reports remain comparable.
        function ordered(group:Dynamic):Array<String> {
            var keys = Reflect.fields(group);
            var pos = [for (key in keys) key=>text.indexOf(Json.stringify(key))];
            keys.sort((a,b) -> pos[a]-pos[b]);
            return keys;
        }
        var cases:Array<Sample> = [];
        for (name in ordered(manifest.unit)) {
            var spec:Dynamic = Reflect.field(manifest.unit,name);
            var path = "unit/src/unit/" + name + ".hx";
            var text = lines(source(path,spec.sha256).toString());
            for (tier in (suite == "core" ? ["core"] : ["core","plus"])) {
                var numbers:Array<Int> = Reflect.field(spec,tier);
                for (n in numbers) {
                    var a = assertion(text[n-1]);
                    var code = "class Main {\n    static function main() {\n        Sys.println(" + a.expr + ");\n    }\n}\n";
                    cases.push({row:{id:name+":"+n,path:path+"#L"+n,kind:"unit",tier:tier,stdout:a.expected+"\n"}, data:Bytes.ofString(code)});
                }
            }
        }
        if (suite == "all") for (id in ordered(manifest.projects)) {
            var spec:Dynamic = Reflect.field(manifest.projects,id);
            var dir = "misc/projects/" + id + "/";
            var row:Dynamic = {id:id,path:dir+"Main.hx",tier:"all"};
            if (spec.code != null) {
                var message = source(dir+"compile-fail.hxml.stderr",spec.stderr_sha256).toString();
                row.kind = "reject";
                row.code = spec.code;
                row.stderr = ~/\n+$/.replace(message,"");
                row.line = Std.parseInt(message.split(":")[1]);
            } else {
                row.kind = "accept";
                row.stdout = spec.stdout;
            }
            cases.push({row:row, data:source(row.path,spec.sha256)});
        }
        return cases;
    }
    static function test(sample:Sample, hxl:String) {
        var row = sample.row;
        var data = ["Main.hx"=>sample.data];
        if (row.kind == "reject") {
            var dir = temp();
            File.saveBytes(dir+"/Main.hx", sample.data);
            var r = Conformance.execute(dir);
            require(r.code == 1 && r.out == "" && ~/\n+$/.replace(r.err,"") == row.stderr, "Unexpected reference result: " + r.err);
            if (hxl != null) Conformance.exercise({error:{code:row.code,line:row.line}},data,hxl);
        } else {
            Conformance.exercise(row,data);
            if (hxl != null) Conformance.exercise(row,data,hxl);
        }
    }
    public static function mainCommand(args:Array<String>) {
        var opt = new Options(args,["list"],["hxl","suite","case"]);
        var suite = opt.choose("suite","all",["core","plus","all"]);
        var cases = catalog(suite);
        var rows:Array<Dynamic> = [for (sample in cases) sample.row];
        var ids = [for (row in rows) Std.string(row.id) => true];
        var units = suite == "core" ? 24 : 48;
        var rejects = suite == "all" ? 16 : 0, accepts = suite == "all" ? 4 : 0;
        require(rows.length == units + rejects + accepts && Lambda.count(ids) == rows.length && count(rows,"kind","unit")==units
            && count(rows,"kind","reject")==rejects && count(rows,"kind","accept")==accepts,
            "Unexpected upstream selection");
        if (opt.has("case")) cases = cases.filter(c -> c.row.id == opt.get("case"));
        require(cases.length>0, "Unknown case in suite");
        if (opt.has("list")) {
            for (s in cases) Sys.println([s.row.id,s.row.kind,s.row.path,s.row.code ?? ""].join(" "));
            return;
        }
        var hxl = opt.has("hxl") ? binary(opt.get("hxl")) : null;
        References.check();
        var mode = hxl == null ? "reference" : "compare";
        var results:Array<Dynamic> = [];
        for (s in cases) {
            var r:Dynamic = Reflect.copy(s.row);
            Reflect.deleteField(r,"stderr");
            try {
                test(s,hxl);
                r.pass = true;
            } catch (e:Dynamic) {
                r.pass = false;
                r.detail = Std.string(e);
            }
            results.push(r);
            display(r.pass,r.id,r.detail);
        }
        var passed = count(results,"pass",true);
        var dst = reports + "upstream-" + mode + "-" + (opt.has("case") ? "filtered" : suite) + ".json";
        writeJson(dst,{utc:utc(),mode:mode,suite:suite,version:References.lock.version,passed:passed,total:results.length,results:results});
        for (kind in ["unit","accept","reject"]) {
            var group = results.filter(r -> r.kind == kind);
            if (group.length > 0) Sys.println(kind + ": " + count(group,"pass",true) + "/" + group.length);
        }
        Sys.println(mode + " " + passed + "/" + results.length + " upstream | " + dst);
        require(passed == results.length, "Upstream comparison failed");
    }
}
