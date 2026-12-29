class Main {
    static function main() {
        var r = ~/ab/;
        try Sys.println(r.matchedLeft()) catch(e:haxe.Exception) Sys.println(e.message);
        try Sys.println(r.map("abc", _ -> null)) catch(e:haxe.Exception) Sys.println(e.message);
        Sys.println(r.map("ccc", _ -> null));
    }
}
