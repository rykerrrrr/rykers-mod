//! A small JSON reader, enough for a glTF file's JSON chunk (no new crate: the workspace has no JSON crate and the
//! build must not download one). Strict: one value, then only white space; nesting at most [`MAX_DEPTH`] deep.

#[derive(Debug, Clone, PartialEq)]
pub(crate) enum Json {
    Null,
    Bool(bool),
    Num(f64),
    Str(String),
    Arr(Vec<Json>),
    Obj(Vec<(String, Json)>),
}

pub(crate) const MAX_DEPTH: usize = 64;

impl Json {
    pub(crate) fn get(&self, key: &str) -> Option<&Json> {
        match self {
            Json::Obj(fields) => fields.iter().find(|(k, _)| k == key).map(|(_, v)| v),
            _ => None,
        }
    }

    pub(crate) fn at(&self, i: usize) -> Option<&Json> {
        match self {
            Json::Arr(items) => items.get(i),
            _ => None,
        }
    }

    pub(crate) fn arr(&self) -> &[Json] {
        match self {
            Json::Arr(items) => items,
            _ => &[],
        }
    }

    pub(crate) fn num(&self) -> Option<f64> {
        match self {
            Json::Num(n) => Some(*n),
            _ => None,
        }
    }

    /// A whole number from 0 to `u32::MAX`, as an index or a count.
    pub(crate) fn index(&self) -> Option<usize> {
        self.num().filter(|n| n.fract() == 0.0 && (0.0..=f64::from(u32::MAX)).contains(n)).map(|n| n as usize)
    }

    pub(crate) fn str(&self) -> Option<&str> {
        match self {
            Json::Str(s) => Some(s),
            _ => None,
        }
    }

    pub(crate) fn bool(&self) -> Option<bool> {
        match self {
            Json::Bool(b) => Some(*b),
            _ => None,
        }
    }

    /// `N` numbers from an array of exactly `N`.
    pub(crate) fn floats<const N: usize>(&self) -> Option<[f64; N]> {
        let a = self.arr();
        if a.len() != N {
            return None;
        }
        let mut out = [0.0; N];
        for (o, v) in out.iter_mut().zip(a) {
            *o = v.num()?;
        }
        Some(out)
    }
}

/// Bytes of the allocator's own bookkeeping for one heap block.
const BLOCK: usize = 16;

pub(crate) fn parse(text: &[u8], budget: usize) -> Result<Json, String> {
    parse_counting(text, budget).map(|(v, _, _)| v)
}

/// [`parse`], the bytes the finished tree takes (root and heap blocks with their capacity) and the largest peak
/// reached while growing them (old+new buffer during reallocation).
pub(crate) fn parse_counting(text: &[u8], budget: usize) -> Result<(Json, usize, usize), String> {
    let mut p = Parser { s: text, at: 0, used: 0, peak: 0, budget };
    p.charge(size_of::<Json>())?;
    p.ws();
    let v = p.value(0)?;
    p.ws();
    if p.at != p.s.len() {
        return Err(format!("JSON: extra bytes at {}", p.at));
    }
    Ok((v, p.used, p.peak))
}

struct Parser<'a> {
    s: &'a [u8],
    at: usize,
    /// Bytes of the tree made so far (a node and the room its Vec takes), to refuse a file that would grow too big.
    used: usize,
    /// Largest live-copy estimate met during the parse (including a reallocation's old+new buffers).
    peak: usize,
    budget: usize,
}

impl Parser<'_> {
    fn charge(&mut self, bytes: usize) -> Result<(), String> {
        self.used = self.used.saturating_add(bytes);
        self.peak = self.peak.max(self.used);
        if self.used > self.budget {
            Err(format!("JSON: too big: more than {} bytes of values", self.budget))
        } else {
            Ok(())
        }
    }

    /// Reserves room for `add` more elements before growing a collection. During reallocation the old and new
    /// buffers are both live, so the budget check includes `used + new_capacity`; then `used` records the actual
    /// reserved capacity (its header charged once on first allocation).
    fn ensure<T>(&mut self, v: &mut Vec<T>, add: usize) -> Result<(), String> {
        let need = v.len().saturating_add(add);
        if need <= v.capacity() {
            return Ok(());
        }
        let elem = size_of::<T>();
        let old = v.capacity();
        let mut new_cap = if old == 0 { 4 } else { old.saturating_mul(2) };
        if new_cap < need {
            new_cap = need;
        }
        let header = if old == 0 { BLOCK } else { 0 };
        let peak = self.used.saturating_add(new_cap.saturating_mul(elem)).saturating_add(header);
        self.peak = self.peak.max(peak);
        if peak > self.budget {
            return Err(format!("JSON: too big: more than {} bytes of values", self.budget));
        }
        v.reserve_exact(new_cap - v.len());
        let actual = v.capacity();
        let grew = actual.saturating_mul(elem).saturating_add(header).saturating_sub(old.saturating_mul(elem));
        self.used = self.used.saturating_add(grew);
        self.peak = self.peak.max(self.used.max(peak));
        if self.used > self.budget {
            return Err(format!("JSON: too big: more than {} bytes of values", self.budget));
        }
        Ok(())
    }

    fn peek(&self) -> Option<u8> {
        self.s.get(self.at).copied()
    }

    fn ws(&mut self) {
        while matches!(self.peek(), Some(b' ' | b'\t' | b'\n' | b'\r')) {
            self.at += 1;
        }
    }

    fn eat(&mut self, word: &[u8]) -> bool {
        if self.s[self.at..].starts_with(word) {
            self.at += word.len();
            true
        } else {
            false
        }
    }

    fn err<T>(&self, what: &str) -> Result<T, String> {
        Err(format!("JSON: {what} at {}", self.at))
    }

    fn value(&mut self, depth: usize) -> Result<Json, String> {
        if depth > MAX_DEPTH {
            return self.err("nested too deep");
        }
        match self.peek() {
            Some(b'{') => self.object(depth),
            Some(b'[') => self.array(depth),
            Some(b'"') => self.string().map(Json::Str),
            Some(b't') if self.eat(b"true") => Ok(Json::Bool(true)),
            Some(b'f') if self.eat(b"false") => Ok(Json::Bool(false)),
            Some(b'n') if self.eat(b"null") => Ok(Json::Null),
            Some(b'-' | b'0'..=b'9') => self.number(),
            _ => self.err("unexpected byte"),
        }
    }

    fn object(&mut self, depth: usize) -> Result<Json, String> {
        self.at += 1;
        let mut fields = Vec::new();
        self.ws();
        if self.peek() == Some(b'}') {
            self.at += 1;
            return Ok(Json::Obj(fields));
        }
        loop {
            self.ws();
            if self.peek() != Some(b'"') {
                return self.err("expected a key");
            }
            let key = self.string()?;
            self.ws();
            if !self.eat(b":") {
                return self.err("expected ':'");
            }
            self.ws();
            let v = self.value(depth + 1)?;
            self.ensure(&mut fields, 1)?;
            fields.push((key, v));
            self.ws();
            match self.peek() {
                Some(b',') => self.at += 1,
                Some(b'}') => {
                    self.at += 1;
                    return Ok(Json::Obj(fields));
                }
                _ => return self.err("expected ',' or '}'"),
            }
        }
    }

    fn array(&mut self, depth: usize) -> Result<Json, String> {
        self.at += 1;
        let mut items = Vec::new();
        self.ws();
        if self.peek() == Some(b']') {
            self.at += 1;
            return Ok(Json::Arr(items));
        }
        loop {
            self.ws();
            let v = self.value(depth + 1)?;
            self.ensure(&mut items, 1)?;
            items.push(v);
            self.ws();
            match self.peek() {
                Some(b',') => self.at += 1,
                Some(b']') => {
                    self.at += 1;
                    return Ok(Json::Arr(items));
                }
                _ => return self.err("expected ',' or ']'"),
            }
        }
    }

    fn hex4(&mut self) -> Result<u32, String> {
        let Some(digits) = self.s.get(self.at..self.at + 4) else { return self.err("short \\u escape") };
        let text = std::str::from_utf8(digits).map_err(|_| "JSON: bad \\u escape".to_string())?;
        let v = u32::from_str_radix(text, 16).map_err(|_| format!("JSON: bad \\u escape at {}", self.at))?;
        self.at += 4;
        Ok(v)
    }

    fn string(&mut self) -> Result<String, String> {
        self.at += 1; // the opening quote
        let mut out: Vec<u8> = Vec::new();
        loop {
            let Some(b) = self.peek() else { return self.err("unterminated string") };
            self.at += 1;
            match b {
                b'"' => return String::from_utf8(out).map_err(|_| "JSON: string not UTF-8".to_string()),
                b'\\' => {
                    let Some(e) = self.peek() else { return self.err("unterminated escape") };
                    self.at += 1;
                    let c = match e {
                        b'"' => '"',
                        b'\\' => '\\',
                        b'/' => '/',
                        b'b' => '\u{8}',
                        b'f' => '\u{c}',
                        b'n' => '\n',
                        b'r' => '\r',
                        b't' => '\t',
                        b'u' => {
                            let hi = self.hex4()?;
                            let code = if (0xD800..0xDC00).contains(&hi) {
                                if !self.eat(b"\\u") {
                                    return self.err("lone surrogate");
                                }
                                let lo = self.hex4()?;
                                if !(0xDC00..0xE000).contains(&lo) {
                                    return self.err("bad surrogate pair");
                                }
                                0x10000 + ((hi - 0xD800) << 10) + (lo - 0xDC00)
                            } else {
                                hi
                            };
                            match char::from_u32(code) {
                                Some(c) => c,
                                None => return self.err("bad code point"),
                            }
                        }
                        _ => return self.err("bad escape"),
                    };
                    let mut buf = [0u8; 4];
                    let encoded = c.encode_utf8(&mut buf).as_bytes();
                    self.ensure(&mut out, encoded.len())?;
                    out.extend_from_slice(encoded);
                }
                0x00..=0x1F => return self.err("control byte in string"),
                _ => {
                    self.ensure(&mut out, 1)?;
                    out.push(b);
                }
            }
        }
    }

    fn number(&mut self) -> Result<Json, String> {
        let start = self.at;
        if self.peek() == Some(b'-') {
            self.at += 1;
        }
        let digits = |p: &mut Self| {
            let from = p.at;
            while matches!(p.peek(), Some(b'0'..=b'9')) {
                p.at += 1;
            }
            p.at > from
        };
        if !digits(self) {
            return self.err("bad number");
        }
        if self.peek() == Some(b'.') {
            self.at += 1;
            if !digits(self) {
                return self.err("bad fraction");
            }
        }
        if matches!(self.peek(), Some(b'e' | b'E')) {
            self.at += 1;
            if matches!(self.peek(), Some(b'+' | b'-')) {
                self.at += 1;
            }
            if !digits(self) {
                return self.err("bad exponent");
            }
        }
        // SAFETY of the unwrap: only ASCII digits, signs, '.', 'e' were taken.
        let text = std::str::from_utf8(&self.s[start..self.at]).unwrap_or("x");
        match text.parse::<f64>() {
            Ok(n) if n.is_finite() => Ok(Json::Num(n)),
            _ => Err(format!("JSON: number out of range at {start}")),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_tree_over_its_budget_is_refused() {
        assert!(parse(b"[1,2,3]", 1000).is_ok());
        let why = parse(b"[0,0,0,0,0,0,0,0,0,0]", 256).unwrap_err();
        assert!(why.contains("too big"), "{why}");
        let why = parse(b"\"0123456789012345678901234567890123456789\"", 100).unwrap_err();
        assert!(why.contains("too big"), "{why}");
    }

    #[test]
    fn json_growth_peak_is_checked_before_realloc() {
        // final capacity 16 fits root + block + 16 bytes exactly, but the realloc keeps capacity 8 and 16 live together.
        let budget = size_of::<Json>() + 16 + BLOCK;
        let why = parse(b"\"0123456789\"", budget).unwrap_err();
        assert!(why.contains("too big"), "{why}");
        assert!(parse(b"\"0123456789\"", budget + 16).is_ok());
    }

    #[test]
    fn the_reported_use_is_reserved_collection_capacity() {
        let (_, used, _) = parse_counting(b"{\"key\":[1,2,3,4,5]}", 100_000).unwrap();
        // root + object fields + array capacity (>= its 5 items), with allocation headers: bounded and at least the
        // slots the values occupy, not a guess of twice every node.
        let min = size_of::<Json>() + size_of::<(String, Json)>() + 5 * size_of::<Json>();
        assert!(used >= min, "{used} < {min}");
        assert!(used < 4096, "{used}");
    }
}

