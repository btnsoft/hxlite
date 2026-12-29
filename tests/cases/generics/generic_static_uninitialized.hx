class Main {
    @:generic static function read<T>(t:T) {
        static var value:Int;
        Sys.println(value);
    }

    static function main() {
        read(0);
    }
}
