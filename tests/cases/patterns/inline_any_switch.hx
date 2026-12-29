class Main {
    static inline function pick(n:Int):Any {
        switch n { case 0: return n; default: return "other"; }
    }
    static function main() Sys.println(pick(0));
}
