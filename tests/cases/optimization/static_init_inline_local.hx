class Main {
    static inline function next(input:Int) {
        var adjusted = input + 1;
        return adjusted;
    }
    static function main() {
        static var item = next(3);
        Sys.println(item);
    }
}
