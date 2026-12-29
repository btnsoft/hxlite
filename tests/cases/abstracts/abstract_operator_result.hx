abstract P<T>(Array<T>) from Array<T> to Array<T> {
    @:op(A >> B) public static function right<X,Y>(a:P<X>, b:P<Y>):P<Y> return b;
    public function pick<S>(left:P<S>):P<S> {
        var right:P<T> = this;
        return left >> right;
    }
}
class Main {
    static function main() {
        var r:P<Int> = [42];
        var l:P<String> = ["first"];
        var v = r.pick(l);
        var a:Array<String> = v;
        var d:Dynamic = a[0];
        Sys.println(Std.isOfType(d,Int));
        Sys.println(Std.isOfType(d,String));
    }
}
