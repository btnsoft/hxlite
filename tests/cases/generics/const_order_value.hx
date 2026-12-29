typedef Tagged<T, @:const N> = T;

class Main {
    static function main() {
        var n:Tagged<Int, 7> = 21;
        var s:Tagged<String, "tag"> = "value";
        Sys.println(s + "=" + n);
    }
}
