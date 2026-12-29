# Comments on the IRoN page

A small Cloudflare Worker (`iron-comments`) with its own D1 database. It is separate from the log server.

Nobody has to moderate:

- Links, email addresses, phone numbers and names that pose as the maker are refused right away.
- Two small models then look at each comment (Workers AI: Llama Guard 3, then IBM Granite for advertising and insults, which is shown a few
  example answers so that complaints and war talk pass). Anything they do not clearly pass is held, and so is everything when they cannot be
  asked. Held comments are deleted after 30 days.
- Two different readers pressing "Report" take a comment down.
- One comment a minute, five an hour, twenty a day from one address; the browser solves a small sum before each. No third-party CAPTCHA.
- No address is stored. For the limits it is scrambled with a salt that is thrown away the next day.

The free plan covers about 500 checked comments a day. What it stores is said in `../PRIVACY.md`; keep the two in step.

    node --test test/comments.test.mjs     tests, no Cloudflare needed
    node test/serve.mjs                    the whole page with working comments on this PC
    python admin.py                        read, answer, hide, delete

First time:

    npx wrangler d1 create iron-comments          then put the id it prints into wrangler.toml
    npx wrangler d1 execute iron-comments --remote --file=schema.sql
    npx wrangler deploy

To deploy a change later, `npx wrangler d1 list` shows the database's id again; put it into `wrangler.toml` first.
