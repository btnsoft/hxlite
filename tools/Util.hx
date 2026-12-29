package tools;

import sys.io.Process;

typedef Result = {code:Int, out:String, err:String}

class Util {
    public static final root = Path.removeTrailingSlashes(FS.fullPath("."));
    public static final ref = root + "/build/reference";
    public static final oracle = ref + "/osx/haxe";
    public static final upstream = ref + "/haxe/tests";
    public static final reports = "build/reports/";
    static var scratch:String;
    static var nextId = 0;

    public static function require(ok:Bool, reason:String) {
        if (!ok) throw reason;
    }

    public static function file(p:String):Bool return FS.exists(p) && !FS.isDirectory(p);
    public static function read(p:String):String return File.getContent(p);
    public static function json(p:String):Dynamic return Json.parse(read(p));
    public static function save(p:String, s:String) {
        var dir = Path.directory(p);
        if (dir != "") FS.createDirectory(dir);
        File.saveContent(p, s);
    }
    public static function writeJson(p:String, value:Dynamic) {
        var tmp = p + "." + Std.random(0x3fffffff) + ".tmp";
        save(tmp, Json.stringify(value, null, "  ") + "\n");
        FS.rename(tmp, p);
    }
    public static function utc():String {
        var d = Date.now();
        return d.getUTCFullYear() + "-" + two(d.getUTCMonth()+1) + "-" + two(d.getUTCDate())
            + "T" + two(d.getUTCHours()) + ":" + two(d.getUTCMinutes()) + ":" + two(d.getUTCSeconds()) + "+00:00";
    }
    public static function two(n:Int):String return Std.string(n).lpad("0", 2);
    public static function lines(s:String):Array<String> {
        var a = s.replace("\r\n", "\n").split("\n");
        if (a[a.length-1] == "") a.pop();
        return a;
    }
    public static function sorted(a:Array<String>):Array<String> {
        a.sort(Reflect.compare);
        return a;
    }
    public static function files(base:String, suffix = ""):Array<String> {
        var out = [];
        function walk(prefix:String) {
            for (name in FS.readDirectory(base + "/" + prefix)) {
                var path = prefix + name;
                if (FS.isDirectory(base + "/" + path)) walk(path + "/");
                else if (name != ".DS_Store" && name.endsWith(suffix)) out.push(path);
            }
        }
        walk("");
        return sorted(out);
    }

    // Each invocation owns one private directory. Running a fixture never shares its cwd with another.
    public static function makeTemp(parent:String, prefix:String):String {
        var p = new Process("/usr/bin/mktemp", ["-d", FS.absolutePath(parent) + "/" + prefix + ".XXXXXXXX"]);
        var path = p.stdout.readAll().toString().trim();
        var status = p.exitCode();
        p.close();
        require(status == 0 && path != "" && FS.isDirectory(path), "Cannot create temporary directory in " + parent);
        return path;
    }
    static function workspace():String {
        if (scratch == null) scratch = makeTemp(Sys.getEnv("TMPDIR") ?? "/tmp", "hxl-tools");
        return scratch;
    }
    public static function temp():String {
        var dir = workspace() + "/case" + nextId++;
        FS.createDirectory(dir);
        return dir;
    }
    public static function cleanup() {
        if (scratch != null && Sys.command("/bin/rm", ["-rf", "--", scratch]) != 0)
            Sys.stderr().writeString("Could not clean " + scratch + "\n");
    }

    public static function run(cmd:Array<String>, ?cwd:String, ?env:Map<String,String>, seconds = 300, merge = false):Result {
        return Runner.execute(cmd,cwd ?? root,env,seconds,merge,workspace()+"/io");
    }

    public static function checked(cmd:Array<String>, ?cwd:String, ?env:Map<String,String>, seconds = 300):String {
        var r = run(cmd, cwd, env, seconds);
        if (r.code != 0) throw cmd.join(" ") + " (exit " + r.code + ")\n" + r.out + r.err;
        return r.out;
    }
    public static function isolated(dir:String, haxe = false):Map<String,String> {
        var env = ["PATH"=>"/usr/bin:/bin", "HOME"=>dir, "LANG"=>"en_US.UTF-8", "TMPDIR"=>dir];
        if (haxe) env["HAXE_STD_PATH"] = ref + "/osx/std";
        return env;
    }
    public static function digest(path:String):String {
        if (FS.stat(path).size >= 256*1024)
            return checked(["shasum", "-a", "256", FS.absolutePath(path)]).substr(0,64);
        return haxe.crypto.Sha256.make(File.getBytes(path)).toHex();
    }
    public static function binary(p:String):String {
        require(file(p), "No executable at " + p);
        return FS.fullPath(p);
    }
    public static function count(rows:Array<Dynamic>, key:String, val:Dynamic):Int {
        var n = 0;
        for (r in rows) if (Reflect.field(r,key) == val) n++;
        return n;
    }
    public static function display(ok:Bool, name:String, ?detail:String) {
        Sys.println((ok ? "PASS " : "FAIL ") + name + (detail == null ? "" : " " + detail));
    }

    public static function cli(command:Array<String>->Void) {
        var code = 0;
        try {
            require(file("tools/Main.hx"),"Run from the hxlite project root");
            command(Sys.args());
        } catch (e:Dynamic) {
            Sys.stderr().writeString(Std.string(e)+"\n");
            #if debug
            Sys.stderr().writeString(haxe.CallStack.toString(haxe.CallStack.exceptionStack())+"\n");
            #end
            code = 1;
        }
        cleanup();
        Sys.exit(code);
    }
}
