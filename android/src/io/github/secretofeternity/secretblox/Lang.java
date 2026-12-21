// Written by i18n/make.py from i18n/strings.txt: do not edit, edit strings.txt and run make.py.
// Each English text (the key): ro, es, es-MX, pt, pt-BR, fr, fr-CA (null in a variant: same as es / pt / fr).
package io.github.secretofeternity.secretblox;

final class Lang {
    static final java.util.HashMap<String, String[]> T = new java.util.HashMap<String, String[]>();
    private static void put(String en, String... v) { T.put(en, v); }
    static {
        put("%d days ago", "acum %d zile", "hace %d días", null, "há %d dias", null, "il y a %d jours", null);
        put("%d hours ago", "acum %d ore", "hace %d horas", null, "há %d horas", null, "il y a %d heures", null);
        put("%d minutes ago", "acum %d min", "hace %d minutos", null, "há %d minutos", null, "il y a %d minutes", null);
        put("%d servers with free places", "Servere cu locuri libere: %d", "%d servidores libres", null, "%d servidores com vagas", null, "%d serveurs avec des places", null);
        put("Add", "Adaugă", "Añadir", "Agregar", "Adicionar", null, "Ajouter", null);
        put("Add a game below: paste its Roblox link (or its number), or in Roblox use \"Share\" and pick SecretBlox.", "Adaugă un joc mai jos: lipește linkul lui de Roblox (sau numărul), ori în Roblox folosește \"Distribuie\" și alege SecretBlox.", "Añade un juego abajo: pega su enlace de Roblox (o su número), o en Roblox usa \"Compartir\" y elige SecretBlox.", "Agrega un juego abajo: pega su enlace de Roblox (o su número), o en Roblox usa \"Compartir\" y elige SecretBlox.", "Adiciona um jogo aqui em baixo: cola o link do Roblox (ou o número), ou no Roblox usa \"Partilhar\" e escolhe o SecretBlox.", "Adicione um jogo aqui embaixo: cole o link do Roblox (ou o número), ou no Roblox use \"Compartilhar\" e escolha o SecretBlox.", "Ajoute un jeu ci-dessous : colle son lien Roblox (ou son numéro), ou dans Roblox utilise « Partager » et choisis SecretBlox.", null);
        put("Cancel", "Anulează", "Cancelar", null, "Cancelar", null, "Annuler", null);
        put("Download the new version", "Descarcă versiunea nouă", "Descargar la versión nueva", null, "Transferir a versão nova", "Baixar a versão nova", "Télécharger la nouvelle version", null);
        put("Fewest players", "Cei mai puțini jucători", "Menos jugadores", null, "Menos jogadores", null, "Moins de joueurs", null);
        put("Game %lld", "Joc %lld", "Juego %lld", null, "Jogo %lld", null, "Jeu %lld", null);
        put("Game link or number", "Linkul sau numărul jocului", "Enlace o número del juego", null, "Link ou número do jogo", null, "Lien ou numéro du jeu", null);
        put("General", "General", "General", null, "Geral", null, "Général", null);
        put("Language", "Limbă", "Idioma", null, "Idioma", null, "Langue", null);
        put("Last played: ", "Ultima dată: ", "Última partida: ", null, "Último jogo: ", "Última partida: ", "Dernière partie : ", null);
        put("Last server", "Ultimul server", "Último servidor", null, "Último servidor", null, "Dernier serveur", null);
        put("Like the phone", "Ca telefonul", "Como el teléfono", "Como el celular", "Como o telemóvel", "Como o celular", "Comme le téléphone", null);
        put("Looking for servers...", "Caut serverele...", "Buscando servidores...", null, "A procurar servidores...", "Procurando servidores...", "Recherche des serveurs...", null);
        put("Looking for the game...", "Caut jocul...", "Buscando el juego...", null, "A procurar o jogo...", "Procurando o jogo...", "Recherche du jeu...", null);
        put("Lowest ping", "Ping minim", "Menor ping", null, "Menor ping", null, "Ping le plus bas", null);
        put("Most players", "Cei mai mulți jucători", "Más jugadores", null, "Mais jogadores", null, "Plus de joueurs", null);
        put("New version: SecretBlox %s!", "Versiune nouă: SecretBlox %s!", "¡Nueva versión: SecretBlox %s!", null, "Nova versão: SecretBlox %s!", null, "Nouvelle version : SecretBlox %s !", null);
        put("No free server right now", "Niciun server liber acum", "Ningún servidor libre ahora", null, "Nenhum servidor livre agora", null, "Aucun serveur libre pour l'instant", null);
        put("No game found in this text: paste the link of the game's page.", "Nu găsesc niciun joc în acest text: lipește linkul paginii jocului.", "No encuentro ningún juego en este texto: pega el enlace de la página del juego.", null, "Não encontro nenhum jogo neste texto: cola o link da página do jogo.", "Não encontrei nenhum jogo neste texto: cole o link da página do jogo.", "Aucun jeu trouvé dans ce texte : colle le lien de la page du jeu.", null);
        put("On Android SecretBlox is the launcher: Android does not let other apps change Roblox (no FastFlags) or add a motion blur without recording the screen.", "Pe Android, SecretBlox este lansatorul: Android nu permite altor aplicații să modifice Roblox (fără FastFlag-uri) sau să adauge motion blur fără să înregistreze ecranul.", "En Android, SecretBlox es el lanzador: Android no deja que otras apps cambien Roblox (sin FastFlags) ni que añadan motion blur sin grabar la pantalla.", "En Android, SecretBlox es el lanzador: Android no deja que otras apps cambien Roblox (sin FastFlags) ni que agreguen motion blur sin grabar la pantalla.", "No Android, o SecretBlox é o lançador: o Android não deixa outras apps mudar o Roblox (sem FastFlags) nem pôr motion blur sem gravar o ecrã.", "No Android, o SecretBlox é o lançador: o Android não deixa outros apps mudarem o Roblox (sem FastFlags) nem colocarem motion blur sem gravar a tela.", "Sur Android, SecretBlox est le lanceur : Android ne laisse pas les autres apps modifier Roblox (pas de FastFlags) ni ajouter un motion blur sans enregistrer l'écran.", null);
        put("Opening Roblox...", "Deschid Roblox...", "Abriendo Roblox...", null, "A abrir o Roblox...", "Abrindo o Roblox...", "Ouverture de Roblox...", null);
        put("Play", "Joacă", "Jugar", null, "Jogar", null, "Jouer", null);
        put("Play  (your games)", "Joacă  (jocurile tale)", "Jugar  (tus juegos)", null, "Jogar  (os teus jogos)", "Jogar  (seus jogos)", "Jouer  (tes jeux)", null);
        put("Refresh list", "Reîmprospătează", "Actualizar lista", null, "Atualizar lista", null, "Actualiser", null);
        put("Remove", "Scoate", "Quitar", null, "Tirar", null, "Retirer", null);
        put("Remove %s from the list?", "Scoți %s din listă?", "¿Quitar %s de la lista?", null, "Tirar %s da lista?", null, "Retirer %s de la liste ?", null);
        put("Roblox asks to wait: try again soon.", "Roblox cere să aștepți: reîncearcă în curând.", "Roblox pide esperar: vuelve a intentarlo pronto.", null, "O Roblox pede para esperar: tenta de novo daqui a pouco.", "O Roblox pede para esperar: tente de novo daqui a pouco.", "Roblox demande d'attendre : réessaie bientôt.", null);
        put("Roblox does not answer (internet?).", "Roblox nu răspunde (internet?).", "Roblox no responde (¿internet?).", null, "O Roblox não responde (internet?).", null, "Roblox ne répond pas (Internet ?).", null);
        put("Roblox does not know this game (or does not answer).", "Roblox nu cunoaște acest joc (sau nu răspunde).", "Roblox no conoce este juego (o no responde).", null, "O Roblox não conhece este jogo (ou não responde).", null, "Roblox ne connaît pas ce jeu (ou ne répond pas).", null);
        put("Roblox not found (no roblox:// link).", "Nu găsesc Roblox (lipsește roblox://).", "No encuentro Roblox (falta roblox://).", null, "Não encontro o Roblox (falta roblox://).", null, "Roblox introuvable (roblox:// manquant).", null);
        put("Servers", "Servere", "Servidores", null, "Servidores", null, "Serveurs", null);
        put("Tap a server to join it. The ping is the average of the players in that server.", "Atinge un server ca să intri. Pingul este media jucătorilor de pe acel server.", "Toca un servidor para entrar. El ping es la media de los jugadores de ese servidor.", "Toca un servidor para entrar. El ping es el promedio de los jugadores de ese servidor.", "Toca num servidor para entrar. O ping é a média dos jogadores desse servidor.", "Toque em um servidor para entrar. O ping é a média dos jogadores desse servidor.", "Touche un serveur pour le rejoindre. Le ping est la moyenne des joueurs de ce serveur.", null);
        put("Tell me when a new version comes out", "Anunță-mă când apare o versiune nouă", "Avísame cuando salga una versión nueva", null, "Avisa-me quando sair uma versão nova", "Me avise quando sair uma versão nova", "Préviens-moi quand une nouvelle version sort", null);
        put("an hour ago", "acum o oră", "hace una hora", null, "há uma hora", null, "il y a une heure", null);
        put("just now", "chiar acum", "ahora mismo", null, "agora mesmo", null, "à l'instant", null);
        put("players", "jucători", "jugadores", null, "jogadores", null, "joueurs", null);
        put("yesterday", "ieri", "ayer", null, "ontem", null, "hier", null);
    }
}
