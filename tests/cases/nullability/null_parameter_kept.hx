abstract A<T>(Dynamic) {}
abstract C<T>(Dynamic) { @:from static function f1<T>(v:A<T>):C<T> return cast v; }
class Main { static function main() { var c:C<Array<Int>> = (null : A<Null<Dynamic>>); } }
