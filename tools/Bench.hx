package tools;

import tests.compare.References;

private typedef Stats = {median:Float,min:Float,max:Float,runs:Int}

class Bench {
    static function collect(data:Map<String,Array<Float>>,text:String,?checksums:Map<String,String>) {
        var seen = new Map<String,Bool>();
        for (line in lines(text)) {
            var parts = ~/\s+/g.split(line.trim());
            var name = parts[0], value = Std.parseFloat(parts[1]);
            require(parts.length==(checksums==null ? 2 : 3) && !seen.exists(name) && Math.isFinite(value) && value>=0,
                "Unexpected benchmark output: "+line);
            seen[name] = true;
            if (checksums!=null) {
                require(!checksums.exists(name) || checksums[name]==parts[2],"Different results for "+name);
                checksums[name] = parts[2];
            }
            if (!data.exists(name)) data[name] = [];
            data[name].push(value);
        }
        require(seen.keys().hasNext(),"Missing benchmark output");
    }
    static function summary(v:Array<Float>,runs:Int):Stats {
        require(v!=null && v.length==runs,"Missing benchmark run");
        v.sort(Reflect.compare);
        var m = Std.int(v.length/2);
        return {median:v.length%2==0 ? (v[m-1]+v[m])/2 : v[m],min:v[0],max:v[v.length-1],runs:v.length};
    }
    static function fixed(v:Float, places:Int):String {
        var scale = Math.pow(10,places);
        var s = Std.string(Math.round(v*scale)).lpad("0",places+1);
        return s.substr(0,s.length-places)+"."+s.substr(-places);
    }
    static function show(s:Stats, places:Int):String {
        return fixed(s.median,places)+" ("+fixed(s.min,places)+" to "+fixed(s.max,places)+")";
    }

    public static function mainCommand(args:Array<String>) {
        var opt = new Options(args,[],["runs","out"]);
        var runs = opt.integer("runs",9);
        require(runs>0,"--runs must be positive");
        References.check();
        var dir = temp(), bench = root+"/tests/bench", border = dir+"/border";
        checked(["cmake","-S",root,"-B",dir,"-DCMAKE_BUILD_TYPE=Release"]);
        checked(["cmake","--build",dir,"--parallel","8","--target","hxl"]);
        checked(["cc","-std=c17","-pedantic-errors","-O3","-DNDEBUG","-I","dist","-o",border,
            "tests/bench/border.c","dist/libhxl.c","-lm"]);
        var env = Sys.environment();
        env["HAXE_STD_PATH"] = ref+"/osx/std";
        var sums = new Map<String,String>();
        var hx = new Map<String,Array<Float>>(), vm = new Map<String,Array<Float>>(), edge = new Map<String,Array<Float>>();
        for (_ in 0...runs) {
            collect(hx,checked([oracle,"-cp",".","-main","Main","--interp"],bench,env),sums);
            collect(vm,checked([dir+"/hxl","run","Main.hx"],bench,env),sums);
            collect(edge,checked([border]));
        }
        var kernels = {}, boundaries = {};
        Sys.println("ms".rpad(" ",14)+"Haxe --interp".lpad(" ",28)+"hxlite".lpad(" ",28)+"  hxlite/Haxe");
        for (name in sorted([for (k in sums.keys()) k])) {
            var a = summary(hx[name],runs), b = summary(vm[name],runs);
            Reflect.setField(kernels,name,{haxe:a,hxl:b,checksum:sums[name]});
            Sys.println(name.rpad(" ",14)+show(a,2).lpad(" ",28)+show(b,2).lpad(" ",28)+"  "+(a.median>0 ? fixed(b.median/a.median,2) : "-"));
        }
        Sys.println("\nborder, microseconds");
        for (name in sorted([for (k in edge.keys()) k])) {
            var s = summary(edge[name],runs);
            Reflect.setField(boundaries,name,s);
            Sys.println(name.rpad(" ",24)+show(s,4));
        }
        var mac = Sys.systemName()=="Mac";
        var cpu = checked(mac ? ["sysctl","-n","machdep.cpu.brand_string"] : ["uname","-m"]).trim();
        var load = mac ? checked(["sysctl","-n","vm.loadavg"]).replace("{","").replace("}","").trim() : read("/proc/loadavg").trim();
        var environment = {cpu:cpu,system:checked(["uname","-srm"]).trim(),cc:lines(checked(["cc","--version"]))[0],
            load:~/\s+/g.split(load).slice(0,3).map(Std.parseFloat),haxe:References.lock.version,dist:digest("dist/libhxl.c")};
        writeJson(opt.get("out",reports+"bench.json"),{utc:utc(),runs:runs,environment:environment,kernels_ms:kernels,border_us:boundaries});
        Sys.println(Json.stringify(environment));
    }
}
