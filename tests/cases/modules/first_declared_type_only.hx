abstract A<T>(Dynamic) {}
class P {}
abstract C(Dynamic) { @:to function t1():P return cast this; }
abstract B<T>(Dynamic) to A<String> to T {}
class Main { static function main() { var p:P = (null : B<C>); } }
