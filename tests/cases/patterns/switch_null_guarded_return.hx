class Main {
    static function text(x:Null<Int>, ok:Bool):String {
        switch x { case null if (ok): return "empty"; }
    }
    static function main() Sys.println(text(null, true));
}
