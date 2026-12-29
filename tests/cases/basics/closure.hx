class Main {
    static function main() {
        var x = 5;
        var add = (y:Int) -> x + y;
        x = 9;
        Sys.println(add(2));
    }
}
