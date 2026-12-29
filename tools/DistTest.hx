package tools;

class DistTest {
    public static function mainCommand(args:Array<String>) {
        var opt = new Options(args,[],["opt"]);
        var level = opt.get("opt","O2");
        require(~/^O([0-3sgz]|fast)$/.match(level),"Expected a compiler optimization level such as O2");
        var first = temp(), second = temp();
        Amalgamate.generate(first,false);
        Amalgamate.generate(second,false);
        var dir = temp();
        for (f in ["libhxl.c","libhxl.h"]) {
            var data = File.getBytes(first+"/"+f);
            require(data.compare(File.getBytes(second+"/"+f))==0, "Output is not reproducible: "+f);
            require(data.compare(File.getBytes("dist/"+f))==0, "Stale dist/"+f);
            File.copy("dist/"+f,dir+"/"+f);
        }
        Sys.println("PASS reproducible and up to date");
        File.copy("tests/native/check.h",dir+"/check.h");
        var env = ["PATH"=>"/usr/bin:/bin","HOME"=>"/nonexistent"];
        var cc = ["cc"].concat(CheckC17.flags).concat(["-"+level]);
        var start = haxe.Timer.stamp();
        checked(cc.concat(["-c","libhxl.c"]),dir,env);
        Sys.println("PASS libhxl.c compiles, "+Math.round((haxe.Timer.stamp()-start)*10)/10+"s, "+FS.stat(dir+"/libhxl.o").size+" bytes of object code");
        var symbols = checked(["nm","-gU","libhxl.o"],dir,env);
        for (line in lines(symbols)) if (line.trim()!="") {
            var name = ~/\s+/g.split(line.trim()).pop();
            require(~/^_*hxl_/.match(name),"Foreign symbol " + name);
        }
        var errors = 0;
        for (client in ["api/host.c","api/api.c","api/reload.c","api/embed.c","api/game.c","api/process.c"]) {
            var exe = Path.withoutExtension(client.replace("/","_"));
            File.copy("tests/"+client,dir+"/"+exe+".c");
            checked(cc.concat(["-o",exe,exe+".c","libhxl.o","-lm"]),dir,env);
            var r = run([dir+"/"+exe],dir,env,120);
            display(r.code==0,"tests/"+client,lines((r.out+r.err).trim()).pop());
            if (r.code!=0) errors++;
        }
        require(errors==0,"Failed distribution clients: "+errors);
    }
}
