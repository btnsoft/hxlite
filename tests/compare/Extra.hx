package tests.compare;

import tools.Options;
import tools.Util.*;

class Extra {
    public static function mainCommand(args:Array<String>) {
        var opt = new Options(args,["reference-only"],["hxl","case"]);
        opt.exclusive(["reference-only","hxl"],true);
        var paths = [for (e in Corpus.verifyTree()) e.path=>true];
        References.check();
        var hxl = opt.has("hxl") ? binary(opt.get("hxl")) : null;
        var mode = hxl == null ? "reference" : "compare";
        var results:Array<Dynamic> = [];
        var lengths = new Map<String,Int>();
        for (row in Conformance.cases(false)) {
            var name:String = row.id;
            if (opt.has("case") && name!=opt.get("case")) continue;
            var path:String = row.source;
            require(paths.exists(path),"Unknown upstream path for " + name);
            if (!lengths.exists(path)) lengths[path] = lines(read(upstream+"/"+path)).length;
            require(row.line>=1 && row.line<=lengths[path],"Invalid upstream line for " + name);
            require(Reflect.hasField(row,"stdout")!=Reflect.hasField(row,"error"),"Expected stdout or error for " + name);
            var data = Conformance.sources(row.base);
            var result:Dynamic = {id:name,source:path,line:row.line,pass:false,phase:"reference"};
            try {
                Conformance.exercise(row,data);
                if (hxl != null) {
                    result.phase = "compare";
                    Conformance.exercise(row,data,hxl);
                }
                result.pass = true;
            } catch (e:Dynamic) result.detail = Std.string(e);
            display(result.pass,result.phase + " " + name,result.detail);
            results.push(result);
        }
        require(results.length>0,"Expected at least one test");
        var passed = count(results,"pass",true);
        var dst = reports+"extra-"+mode+(opt.has("case") ? "-filtered" : "")+".json";
        writeJson(dst,{mode:mode,utc:utc(),compiler:digest(hxl ?? oracle),passed:passed,total:results.length,results:results});
        Sys.println(mode + " " + passed + "/" + results.length + " extra");
        require(passed==results.length,"Extra tests failed");
    }
}
