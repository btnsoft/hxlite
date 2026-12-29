class Left<T=Right> { public function new() {} }
class Right<T=Left> { public function new() {} }
class Pair<X, Y=Pair<Int>> { public function new() {} }
class Main<T=Main> {
    static function main() {
        Sys.println(new Left());
        Sys.println(new Right());
        Sys.println(new Pair<Int>());
    }
}
