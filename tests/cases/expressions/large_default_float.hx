class Main {
    static function f(z = 5000000000) return z;
    static function main() {
        Sys.println(f());
        Sys.println(f(2.25));
    }
}
