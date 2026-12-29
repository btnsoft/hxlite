class Base<T> { public function new(a:T, ?b:String) {} }
@:build(Look.build()) class Kid extends Base<Int> { var x = 1; }
class Grandkid extends Kid {}
class Valued { var x = 1; }
class Empty { var x:Int; }

class Main {
    static function main() Sys.println(Look.all());
}
