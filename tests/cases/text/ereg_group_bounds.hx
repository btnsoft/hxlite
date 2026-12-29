class Main {
    static function main() {
        var n:Null<Int> = null;
        var r = ~/x/;
        try Sys.println(r.matched(n)) catch(e:Dynamic) Sys.println(e);
        r.match("x");
        for (i in [null,0,1,2147483647,-1])
            try Sys.println(r.matched(i)) catch(e:Dynamic) Sys.println(e);
    }
}
