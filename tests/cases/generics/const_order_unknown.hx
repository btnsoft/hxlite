class Box<T> {}

class Main {
    static function main() {
        var box:Box<Int,
            Missing> = null;
        Sys.println(box);
    }
}
