class Main {
    static function fact(n:Int):Int {
        if (n <= 1) return 1;
        return n * fact(n - 1);
    }
    static function main() {
        Sys.println(fact(5));
    }
}
