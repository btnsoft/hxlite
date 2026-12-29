class Box<T> {}

class Main {
    static function main() {
        var box:Box<Int,
            String,
            Missing> = null;
        Sys.println(box);
    }
}
