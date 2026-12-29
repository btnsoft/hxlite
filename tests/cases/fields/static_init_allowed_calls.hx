class Box {
    public var value:Int;
    public inline function new(input:Int) {
        var adjusted = input + 2;
        value = adjusted;
    }
}
class Main {
    static inline function twice(input:Int) return input + input;
    static function ordinary(input:Int) {
        var adjusted = input + 1;
        return adjusted;
    }
    static inline function first(input:Int) {
        var unused = input + 1;
        return input;
    }
    static function main() {
        static var doubled = twice(1 + 2);
        static var ordinaryValue = ordinary(7);
        static var box = new Box(9);
        static var kept = first(12);
        Sys.println(doubled);
        Sys.println(ordinaryValue);
        Sys.println(box.value);
        Sys.println(kept);
    }
}
