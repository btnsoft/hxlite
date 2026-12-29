class Main { static function main() { function f(t) { if (t == null) return; trace(t.v); f(t.next); } f({v:1, next:{v:2, next:null}}); } }
