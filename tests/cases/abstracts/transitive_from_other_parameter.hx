class Q {} class P {}
@:transitive abstract C<T, U>(Dynamic) to T { @:from static function f1<T, U>(v:U):C<T, U> return cast v; }
class Main { static function main() { var c:C<Int, P> = (null : Q); } }
