class Main {
    @:generic static inline function copy<T>(input:T) {
        static final captured = () -> input;
        return captured();
    }

    static function main() {
        Sys.println(copy(1));
        Sys.println(copy("a"));
    }
}
