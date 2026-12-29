package tests.compare;

import haxe.io.Path;
import sys.FileSystem as FS;
import tools.Options;
import tools.Util.*;
using StringTools;

/** Expose only the two local reference modules, without copying the SDK into the library. */
class ShaProfile {
    static final modules = [
        "Sha224.hx" => "562916eae0dffcde3037131edd027346bd79de89ecc2cd8afd7ef5f02f3bd053",
        "Sha256.hx" => "697744bb59ca6f404a2da8a0c7ebcf5aaca7f24f7e022a91b770edbdced8fdc1"
    ];

    static function isLink(p:String):Bool return run(["/bin/test","-L",p]).code == 0;

    static function matches(dest:String,src:String):Bool {
        var haxeDir = dest+"/haxe", crypto = haxeDir+"/crypto";
        for (p in [dest,haxeDir,crypto]) if (isLink(p) || !FS.isDirectory(p)) return false;
        if (FS.readDirectory(dest).join("/")!="haxe" || FS.readDirectory(haxeDir).join("/")!="crypto"
            || FS.readDirectory(crypto).length!=2) return false;
        for (name in modules.keys()) {
            var p = crypto+"/"+name;
            if (!isLink(p) || !file(p) || run(["/bin/test",p,"-ef",src+"/"+name]).code!=0) return false;
        }
        return true;
    }

    public static function mainCommand(args:Array<String>) {
        var opt = new Options(args,[],["std","out"]);
        var src = FS.absolutePath(opt.get("std",ref+"/osx/std")+"/haxe/crypto");
        var dest = Path.removeTrailingSlashes(FS.absolutePath(opt.get("out","build/haxe437-sha")));
        for (name => expected in modules) {
            var p = src+"/"+name;
            require(file(p) && haxe.crypto.Sha256.make(haxe.io.Bytes.ofString(read(p).replace("\r\n","\n"))).toHex()==expected,
                p+" does not match Haxe 4.3.7");
        }
        var parent = Path.directory(dest);
        FS.createDirectory(parent);
        if (FS.exists(dest) || isLink(dest)) {
            require(matches(dest,src),"Choose another --out directory. Already in use: "+dest);
        } else {
            var stage = makeTemp(parent,".hxl-profile");
            try {
                var crypto = stage+"/profile/haxe/crypto";
                FS.createDirectory(crypto);
                for (name in modules.keys()) checked(["ln","-s",src+"/"+name,crypto+"/"+name]);
                require(!FS.exists(dest) && !isLink(dest),"Destination already exists: "+dest);
                FS.rename(stage+"/profile",dest);
            } catch (e:Dynamic) {
                Sys.command("/bin/rm",["-rf","--",stage]);
                throw e;
            }
            FS.deleteDirectory(stage);
        }
        Sys.println("-cp "+dest);
    }
}
