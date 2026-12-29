extern abstract Amount(Int) from Int to Int {
    @:op(A+=B) static function add(a:Amount, b:Int):Amount;
    @:op(-A) static function negate(a:Amount):Amount;
    @:op(A*B) static inline function multiply(a:Amount, b:Int):Amount return cast 17;
}
class Main {
    static function main() {
        var n:Amount = 3;
        n += 7;
        Sys.println(n);
        Sys.println(-n);
        Sys.println(n * 2);
    }
}
