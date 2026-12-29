package tests.compare;

import sys.FileSystem as FS;
import tools.Options;
import tools.Util.*;
using StringTools;

class References {
    public static var lock(get,never):Dynamic;
    static var config:Dynamic;
    static function get_lock():Dynamic {
        if (config==null) config = json("tests/compare/lock.json");
        return config;
    }

    public static function check() {
        require(file(oracle) && digest(oracle) == lock.haxe_binary_sha256, "Missing or modified Haxe binary. See tools/README.md");
        var version = checked([oracle, "--version"], null, null, 10).trim();
        require(version == lock.version, "Unexpected Haxe version " + version);
        Sys.println("Haxe " + version + " binary SHA-256 OK");
    }

    static function fetch(name:String, meta:Dynamic) {
        var dst = ref + "/" + name;
        if (FS.exists(dst)) return;
        var dir = makeTemp(ref, ".tmp-" + name);
        try {
            var archive = dir + "/archive.tgz";
            checked(["curl", "-fsSL", "--proto", "=https", "--proto-redir", "=https", "--max-time", "180",
                "--retry", "2", "-o", archive, meta.url], null, null, 600);
            require(digest(archive) == meta.sha256, "Archive checksum mismatch: " + name);
            var staged = dir + "/snapshot";
            FS.createDirectory(staged);
            checked(["tar", "-xzf", archive, "-C", staged, "--strip-components=1"]);
            require(!FS.exists(dst), "Destination exists: " + dst);
            FS.rename(staged, dst);
            Sys.println("Restored " + name);
        } catch (e:Dynamic) {
            Sys.command("/bin/rm", ["-rf", "--", dir]);
            throw e;
        }
        Sys.command("/bin/rm", ["-rf", "--", dir]);
    }

    public static function mainCommand(args:Array<String>) {
        var opt = new Options(args, ["fetch"], []);
        if (opt.has("fetch")) {
            require(Sys.systemName() == "Mac", "The pinned binary targets macOS");
            FS.createDirectory(ref);
            for (name in ["haxe", "manual", "osx", "utest"]) fetch(name, Reflect.field(lock.archives, name));
        }
        for (p in ["haxe/src/syntax/grammar.mly", "haxe/tests/README.md", "haxe/std/Std.hx",
            "manual/content/05-expression.md", "osx/std/Std.hx", "utest/src/utest/Runner.hx"])
            require(file(ref + "/" + p), "Missing " + p);
        check();
        Sys.println("Source, tests, manual, utest and std entry points present.");
    }
}
