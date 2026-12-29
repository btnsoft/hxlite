extern abstract Amount(Int) from Int {
    @:op(A+B) static function add(a:Amount, b:Int):Bool;
}
class Main {
    static function main() {
        var n:Amount = 3;
        Sys.println(n + 5);
    }
}
