class Main {
    static function id<T>(v:T):T return v;
    static function main() {
        Sys.println(id(5));
        Sys.println(id("two"));
    }
}
