class Main { macro static function m(e) return macro 1; static function main() { trace(m(<a b={1} />)); trace(m(<(a) />)); } }
