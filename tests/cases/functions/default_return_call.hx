class Main {
    static function other() return 2;
    static function take(x:Int = (function(n = 4) { return return other(); })()) return x;
    static function main() {
        Sys.println(take());
        Sys.println(take(20));
    }
}
