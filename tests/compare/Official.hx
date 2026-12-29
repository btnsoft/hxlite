package tests.compare;

import haxe.Json;
import sys.FileSystem as FS;
import tools.Options;
import tools.Util.*;
using StringTools;

private typedef Profile = {folder:String,args:Array<String>,?config:String}

class Official {
    static final names = ["unit","null","null-js","optimization","threads"];
    static function profile(name:String):Profile {
        return switch name {
            case "unit": {folder:"unit",args:["compile-macro.hxml"],config:"compile-each.hxml"};
            case "null": {folder:"nullsafety",args:["test.hxml"]};
            case "null-js": {folder:"nullsafety",args:["test-js-es6.hxml"]};
            case "optimization": {folder:"optimization",args:["run.hxml"]};
            case "threads": {folder:"threads",args:["build.hxml","--interp"],config:"build.hxml"};
            default: throw "Unknown suite " + name;
        }
    }

    static function summary(name:String,text:String):Dynamic {
        if (name=="unit" || name=="threads") {
            var numbers = new Map<String,Int>();
            var re = ~/^(assertations|successes|errors|failures|warnings): (\d+)/;
            for (line in lines(text)) if (re.match(line)) numbers[re.matched(1)] = Std.parseInt(re.matched(2));
            var n = numbers["assertations"];
            require(n!=null && n>0 && numbers["successes"]==n && numbers["errors"]==0 && numbers["failures"]==0
                && numbers["warnings"]==0 && text.contains("ALL TESTS OK (success: true)"),"utest did not report a clean run");
            return {assertions:n};
        }
        if (name=="optimization") {
            var checks = 0, groups = 0;
            var re = ~/Done (\d+) tests \((\d+) failures\)/g;
            re.map(text,function(m) {
                require(Std.parseInt(m.matched(2))==0,"Optimization tests failed");
                groups++;
                checks += Std.parseInt(m.matched(1));
                return "";
            });
            require(groups==4 && text.contains("SUCCESS: true"),"Incomplete optimization results");
            return {checks:checks};
        }
        var re = ~/(\d+) expected errors spotted/;
        require(re.match(text) && Std.parseInt(re.matched(1))>0 && text.contains("Compile-time tests passed."),"Null safety validation missing");
        return {expected_errors:Std.parseInt(re.matched(1))};
    }

    static function execute(name:String):Dynamic {
        var spec = profile(name), dir = temp(), cwd = dir+"/"+spec.folder;
        checked(["cp","-R",upstream+"/"+spec.folder,cwd]);
        if (spec.config != null) {
            FS.createDirectory(dir+"/utest");
            checked(["cp","-R",ref+"/utest/src",dir+"/utest/src"]);
            var path = cwd+"/"+spec.config;
            var text = read(path).replace("--library utest","-lib utest");
            require(text.split("-lib utest").length == 2, "Unexpected HXML dependency");
            save(path,text.replace("-lib utest","-cp ../utest/src\n-D utest=1.13.2\n"+read(ref+"/utest/extraParams.hxml")));
        }
        var r = run([oracle].concat(spec.args),cwd,isolated(dir,true),120,true);
        save(reports+"official-"+name+".log",r.out);
        require(r.code == 0,"Haxe exit " + r.code + ", see log");
        return summary(name,r.out);
    }

    public static function mainCommand(args:Array<String>) {
        var suite = new Options(args,[],["suite"]).choose("suite","all",names.concat(["all"]));
        Corpus.verifyTree();
        References.check();
        var locked = References.lock.utest_files;
        var src = [for (p in files(ref+"/utest/src")) "src/"+p].concat(["extraParams.hxml"]);
        require(src.length==Reflect.fields(locked).length,"Unexpected utest inventory");
        for (p in src) require(digest(ref+"/utest/"+p)==Reflect.field(locked,p),"Unexpected utest file: "+p);
        var report = {mode:"Haxe reference only",utc:utc(),profiles:{}};
        var ok = true;
        for (name in (suite=="all" ? names : [suite])) {
            var info:Dynamic;
            try {
                info = execute(name);
                info.ok = true;
            } catch (e:Dynamic) {
                ok = false;
                info = {ok:false,error:Std.string(e)};
            }
            Reflect.setField(report.profiles,name,info);
            Sys.println("REFERENCE ONLY " + name + " " + Json.stringify(info));
            writeJson(reports+"official-"+suite+".json",report);
        }
        require(ok,"Official reference suite failed");
    }
}
