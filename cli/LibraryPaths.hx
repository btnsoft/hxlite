import haxe.io.Path;
import sys.FileSystem;
import sys.io.File;

// Embedded CLI helper. Only installed libraries are read. A separate hxlite VM
// keeps the manifest reader independent of the project's modules and macros.
class LibraryPaths {
    static function read(path:String):String {
        if (FileSystem.stat(path).size > 1024 * 1024) throw "Library metadata too large: " + path;
        return StringTools.trim(File.getContent(path));
    }

    static function repository():String {
        var dir = Path.removeTrailingSlashes(Sys.getCwd());
        while (dir != "") {
            var local = Path.join([dir, ".haxelib"]);
            if (FileSystem.isDirectory(local)) return local;
            var parent = Path.directory(dir);
            if (parent == dir) break;
            dir = parent;
        }
        var configured = Sys.getEnv("HAXELIB_PATH");
        if (configured != null && configured != "") return configured;
        var home = Sys.getEnv("HOME");
        if (home == null) home = Sys.getEnv("USERPROFILE");
        if (home != null) {
            var file = Path.join([home, ".haxelib"]);
            if (FileSystem.isDirectory(file)) return file;
            if (FileSystem.exists(file)) return read(file);
        }
        throw "No local haxelib repository. Set HAXELIB_PATH or use -cp";
    }

    static function folder(s:String):String {
        if (!~/^[A-Za-z0-9_][A-Za-z0-9_.+-]*$/.match(s)) throw "Invalid library name or version: " + s;
        return s.split(".").join(",");
    }

    public static function resolve(spec:String):Array<String> {
        var colon = spec.indexOf(":");
        var name = colon < 0 ? spec : spec.substr(0, colon);
        var version = colon < 0 ? "" : spec.substr(colon + 1);
        var base = Path.join([repository(), folder(name)]);
        var dev = Path.join([base, ".dev"]);
        var current = Path.join([base, ".current"]);
        var root = base;
        if ((version == "" || version == "dev") && FileSystem.exists(dev)) {
            root = read(dev);
            if (!Path.isAbsolute(root)) root = Path.join([base, root]);
        } else {
            if (version == "" && FileSystem.exists(current)) version = read(current);
            if (version != "") root = Path.join([base, folder(version)]);
        }
        var manifest = Path.join([root, "haxelib.json"]);
        if (!FileSystem.exists(manifest)) throw "Library " + spec + " not found at " + manifest;
        var data:Dynamic = haxe.Json.parse(read(manifest));
        var cp:String = data.classPath;
        if (cp == null || cp == "") cp = ".";
        var source = Path.isAbsolute(cp) ? cp : Path.join([root, cp]);
        if (!FileSystem.isDirectory(source)) throw "Missing library class path: " + source;
        var result = new Array<String>();
        var deps:Dynamic = data.dependencies;
        if (deps != null) for (dep in Reflect.fields(deps)) {
            var v:String = Reflect.field(deps, dep);
            result.push("-lib");
            result.push(v == null || v == "" ? dep : dep + ":" + v);
        }
        result.push("-cp");
        result.push(FileSystem.absolutePath(source));
        result.push("-D");
        result.push(name + "=" + (data.version == null ? "1" : data.version));
        var params = Path.join([root, "extraParams.hxml"]);
        if (FileSystem.exists(params)) result.push(FileSystem.absolutePath(params));
        return result;
    }
}
