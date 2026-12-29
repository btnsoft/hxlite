abstract Values<T>(Array<T>) from Array<T> to Array<T> {
    @:op(A >> B) public static function right<X,Y>(a:Values<X>, b:Values<Y>):Values<Y> return b;
    public function after<S>(first:Values<S>):Values<T> {
        var current:Values<T> = this;
        return Values.right(first, current);
    }
}
class Main {
    static function main() {
        var left:Values<String> = ["first"];
        var right:Values<Int> = [42];
        var direct:Array<Int> = right.after(left);
        var viaOp:Array<Int> = left >> right;
        Sys.println(direct[0] + viaOp[0]);
    }
}
