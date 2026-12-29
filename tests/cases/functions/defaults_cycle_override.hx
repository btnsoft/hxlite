class A<T=A> {
    public function new(x:T) {}
}
class Main {
    static function main() new A<Int>("bad");
}
