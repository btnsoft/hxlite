class Main {
    @:generic static function push<T>(value:T) {
        static var count = 0;
        static var values:Array<T> = [];
        values.push(value);
        Sys.println(++count + ":" + values);
    }

    static function ordinary() {
        static var count = 0;
        Sys.println(++count);
    }

    static function main() {
        push(1);
        push(2);
        push("a");
        ordinary();
        ordinary();
    }
}
