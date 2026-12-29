class Main {
    static inline function pick(n:Int):Any return n >= 0 ? n : "other";
    static inline function dynamicValue(n:Int):Dynamic {
        if (n >= 0) return n; else return "other";
    }
    static function main() {
        Sys.println(pick(2));
        Sys.println(dynamicValue(-1));
    }
}
