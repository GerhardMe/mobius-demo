# The site, built by Nix as on any machine (flake.nix, packages.site), and a web server for it.
FROM docker.io/nixos/nix:2.31.2 AS build
WORKDIR /src
# First only what the build needs (the compiler, the libraries), so a change in the demo doesn't fetch it all again.
COPY flake.nix flake.lock ./
RUN nix --extra-experimental-features 'nix-command flakes' build --cores 4 --no-link path:/src#site.inputDerivation
COPY . .
RUN nix --extra-experimental-features 'nix-command flakes' build --cores 4 -o /result path:/src#site && cp -rL /result /site && chmod -R u=rwX,go=rX /site

FROM docker.io/library/caddy:2.10-alpine
# Caddy's right to use ports under 1024. It isn't needed on 8080, and without extra privileges the program won't start with it.
RUN setcap -r /usr/bin/caddy
COPY deploy/Caddyfile /etc/caddy/Caddyfile
COPY --from=build /site /srv
USER 1000:1000
EXPOSE 8080
CMD ["caddy", "run", "--config", "/etc/caddy/Caddyfile", "--adapter", "caddyfile"]
