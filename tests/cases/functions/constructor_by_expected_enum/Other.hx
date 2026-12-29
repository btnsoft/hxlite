class Other { public static function get() return Kind.A; public static function eq<T>(a:T, b:T) return a == b; public static function is(a:Kind) return a.match(A); }
enum Kind { A; B; C(i:Int); }
