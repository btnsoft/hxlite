typedef Tagged<T, @:const N> = T;

class Main {
    static function main() {
        var n:Tagged<Int, String, Missing> = 1;
        Sys.println(n);
    }
}
