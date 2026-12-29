@:generic class L<T> { public var head:Null<T>; public function new() {} public function add(v:T) head = v; }
class U<T> { var l:L<T>; public function new() l = new L<T>(); public function go(v:T) { l.add(v); return l.head; } } class Main { macro static function m() { return macro $v{new U<Int>().go(3)}; } static function main() trace(m()); }
