class Main {
    @:generic static function unused<T:haxe.Constraints.Constructible<String -> Void>>(t:T) {
        static final created = new T("unused");
        Sys.println(created);
    }

    @:generic static function uncalled<T>(t:T) {
        static var value:Int;
        Sys.println(value);
    }

    static function main() {
        Sys.println("ok");
    }
}
