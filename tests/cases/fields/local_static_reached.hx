class Main {
    static var state = load();

    static function mark(s:String) {
        Sys.println(s);
        return s;
    }

    static function load() {
        static var first = mark("first");
        static var second = mark("second");
        static var value = Later.state;
        return value;
    }

    static function main() {
        Sys.println(state);
        Sys.println(load());
    }
}
class Later {
    public static var state = "initialized";
}
