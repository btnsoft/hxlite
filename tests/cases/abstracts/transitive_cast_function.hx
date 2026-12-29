abstract B(Dynamic) from Array<Bool> {}
@:transitive abstract C(Dynamic) { @:to function t1():Array<Bool> return cast this; }
class Main { static function main() { var b:B = (null : C); trace(b); } }
